//
// Created by Saadat Baig on 19.12.26.
//
#include "pdf_document.h"

#include <qpdf/Pipeline.hh>
#include <qpdf/QPDFObjGen.hh>
#include <qpdf/QPDFEmbeddedFileDocumentHelper.hh>
#include <qpdf/QPDFFileSpecObjectHelper.hh>
#include <qpdf/QPDFPageDocumentHelper.hh>

#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <fstream>
#include <set>
#include <stdexcept>
#include <system_error>
#include <utility>

#include <fcntl.h>
#ifdef _WIN32
#include <io.h>
#include <sys/stat.h>
#else
#include <unistd.h>
#endif


namespace PDFAid::CorePDF
{
    namespace
    {
        class BoundedSink final : public Pipeline {
        public:
            explicit BoundedSink(std::size_t limit, const char* limitError = "Decoded attachment exceeds the permitted size"): Pipeline("PDFAid stream", nullptr), limit_(limit), limitError_(limitError) {}

            void write(const unsigned char* bytes, std::size_t length) override
            {
                if (length > limit_ - data.size()) {
                    throw std::runtime_error(limitError_);
                }
                if (length) data.append(reinterpret_cast<const char*>(bytes), length);
            }

            void finish() override {}

            std::string data;

        private:
            std::size_t limit_;
            const char* limitError_;
        };

        int hexDigit(char c)
        {
            if (c >= '0' && c <= '9') return c - '0';
            if (c >= 'a' && c <= 'f') return c - 'a' + 10;
            if (c >= 'A' && c <= 'F') return c - 'A' + 10;

            throw std::runtime_error("Invalid hexadecimal data");
        }

        std::string toHex(std::string_view data)
        {
            constexpr char digits[] = "0123456789abcdef";
            std::string result;
            result.resize(data.size() * 2);

            for (std::size_t i = 0; i < data.size(); ++i)
            {
                const auto byte = static_cast<unsigned char>(data[i]);
                result[i * 2] = digits[byte >> 4];
                result[i * 2 + 1] = digits[byte & 15];
            }

            return result;
        }

        std::string filenameOnly(std::string name)
        {
            const auto separator = name.find_last_of("/\\");
            if (separator != std::string::npos) name.erase(0, separator + 1);

            return name;
        }

        std::string lowerAscii(std::string name)
        {
            std::ranges::transform(name, name.begin(), [](char c) {
                return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c;
            });

            return name;
        }

        std::string nameValue(QPDFObjectHandle value)
        {
            if (!value.isName()) return {};
            auto name = value.getName();
            if (!name.empty() && name.front() == '/') name.erase(0, 1);

            return name;
        }

        std::string safeFilename(const AttachmentInfo& info, std::string_view requestedName)
        {
            auto name = filenameOnly(requestedName.empty() ? info.filename : std::string(requestedName));

            for (auto& ch : name)
            {
                if (static_cast<unsigned char>(ch) < 32 || ch == '<' || ch == '>' || ch == ':' ||
                    ch == '"' || ch == '|' || ch == '?' || ch == '*') ch = '_';
            }
            while (!name.empty() && (name.back() == '.' || name.back() == ' ')) name.pop_back();

            if (name.empty() || name == "." || name == "..") name = "attachment-" + std::to_string(info.id + 1);

            // Also use Windows-safe filenames on other platforms.
            const auto base = lowerAscii(name.substr(0, name.find('.')));
            if (base == "con" || base == "prn" || base == "aux" || base == "nul" || (base.size() == 4 && (base.starts_with("com") || base.starts_with("lpt")) && base[3] >= '0' && base[3] <= '9'))
            {
                name.insert(name.begin(), '_');
            }

            return name;
        }

        std::filesystem::path writeExclusive(const std::filesystem::path& directory, const std::string& filename, std::string_view data) {
            namespace fs = std::filesystem;
            std::error_code directoryError;
            if (!fs::is_directory(directory, directoryError)) {
                if (directoryError) throw std::system_error(directoryError, "Unable to access destination folder");
                throw std::runtime_error("Destination is not a folder");
            }

            const auto original = fs::u8path(filename);

            for (int attempt = 0; attempt < 1000; ++attempt)
            {
                auto name = original;
                if (attempt) {
                    name = original.stem();
                    name += fs::u8path(" (" + std::to_string(attempt) + ")");
                    name += original.extension();
                }

                const auto path = directory / name;
                // Use the OS-level exclusive-create flag rather than the non-portable
                // "wbx" stdio mode. The name is reserved atomically and never overwritten.
#ifdef _WIN32
                const int fd = _wopen(path.c_str(), _O_WRONLY | _O_CREAT | _O_EXCL | _O_BINARY,
                                      _S_IREAD | _S_IWRITE);
#else
                const int fd = ::open(path.c_str(), O_WRONLY | O_CREAT | O_EXCL, 0666);
#endif

                if (fd < 0) {
                    const int error = errno;
                    std::error_code statusError;
                    if (error == EEXIST || fs::exists(fs::symlink_status(path, statusError))) continue;

                    throw std::system_error(error, std::generic_category(),"Unable to create attachment in selected folder");
                }

#ifdef _WIN32
                auto* file = _fdopen(fd, "wb");
#else
                auto* file = ::fdopen(fd, "wb");
#endif

                if (!file) {
                    const int error = errno;
#ifdef _WIN32
                    _close(fd);
#else
                    ::close(fd);
#endif
                    std::error_code ignored;
                    fs::remove(path, ignored);

                    throw std::system_error(error, std::generic_category(), "Unable to open attachment for writing");
                }

                const auto count = std::fwrite(data.data(), 1, data.size(), file);
                const auto closeResult = std::fclose(file);

                if (count != data.size() || closeResult != 0) {
                    std::error_code ignored;
                    fs::remove(path, ignored);
                    throw std::runtime_error("Unable to write the complete attachment");
                }

                return path;
            }

            throw std::runtime_error("Unable to find an unused attachment filename");
        }

    }


    void PdfDocument::close() noexcept
    {
        entries_.clear();
        pdf_.reset();
        std::string{}.swap(bytes_);
        expectedBytes_ = 0;
    }

    std::size_t PdfDocument::loadFile(const std::filesystem::path& path)
    {
        // Read before replacing the current document so a failed picker/open
        // does not invalidate the document the user is already inspecting.
        std::ifstream file(path, std::ios::binary | std::ios::ate);
        if (!file) throw std::runtime_error("Unable to open PDF file");

        const auto length = file.tellg();
        if (length <= 0 || static_cast<std::uintmax_t>(length) > maxPdfBytes) {
            throw std::runtime_error("PDF must be between 1 byte and 256 MiB");
        }

        std::string buffer(static_cast<std::size_t>(length), '\0');
        file.seekg(0);
        if (!file.read(buffer.data(), static_cast<std::streamsize>(buffer.size()))) {
            throw std::runtime_error("Unable to read complete PDF file");
        }

        close();

        bytes_ = std::move(buffer);
        expectedBytes_ = bytes_.size();

        return expectedBytes_;
    }

    std::string PdfDocument::readHex(std::size_t offset, std::size_t length) const
    {
        if (!length || length > chunkBytes || offset > bytes_.size() || length > bytes_.size() - offset) {
            throw std::runtime_error("Invalid PDF read chunk");
        }

        return toHex(std::string_view(bytes_).substr(offset, length));
    }

    void PdfDocument::begin(std::size_t expectedBytes)
    {
        if (!expectedBytes || expectedBytes > maxPdfBytes) {
            throw std::runtime_error("PDF must be between 1 byte and 256 MiB");
        }

        close();

        bytes_.reserve(expectedBytes);
        expectedBytes_ = expectedBytes;
    }

    void PdfDocument::appendHex(std::string_view hex)
    {
        if (pdf_ || !expectedBytes_ || hex.empty() || hex.size() % 2 || hex.size() / 2 > chunkBytes || hex.size() / 2 > expectedBytes_ - bytes_.size())
        {
            throw std::runtime_error("Invalid PDF upload chunk");
        }

        std::string chunk;
        chunk.resize(hex.size() / 2);
        for (std::size_t i = 0; i < chunk.size(); ++i)
        {
            chunk[i] = static_cast<char>((hexDigit(hex[i * 2]) << 4) | hexDigit(hex[i * 2 + 1]));
        }

        bytes_.append(chunk);
    }

    DocumentInfo PdfDocument::finish(const std::string& password)
    {
        if (pdf_ || !expectedBytes_ || bytes_.size() != expectedBytes_) {
            throw std::runtime_error("PDF upload is incomplete");
        }

        try {
            pdf_ = std::make_unique<QPDF>();
            pdf_->processMemoryFile("PDF document", bytes_.data(), bytes_.size(), password.c_str());
            catalogAttachments();

            DocumentInfo info{
                .pdfVersion = pdf_->getPDFVersion(),
                .pageCount = static_cast<int>(QPDFPageDocumentHelper(*pdf_).getAllPages().size()),
                .attachments = {}
            };

            // The /Info dictionary is native PDF data. Decode the XMP stream
            // separately on demand rather than loading it while opening the PDF.
            try {
                info.encrypted = pdf_->isEncrypted();
                info.linearized = pdf_->isLinearized();
                info.hasXmp = pdf_->getRoot().getKey("/Metadata").isStream();

                auto dictionary = pdf_->getTrailer().getKey("/Info");
                if (dictionary.isDictionary()) {
                    for (auto [key, value] : dictionary.getDictAsMap())
                    {
                        std::string text;
                        if (value.isString()) {
                            text = value.getUTF8Value();
                        } else if (value.isBool() || value.isInteger() || value.isReal() || value.isName()) {
                            text = value.unparseResolved();
                        } else {
                            continue; // Only scalar document information fields.
                        }

                        // PDF names are not necessarily UTF-8. Use their escaped
                        // PDF representation for custom keys before crossing JSON.
                        auto label = QPDFObjectHandle::newName(key).unparse().substr(1);
                        info.metadata.push_back({std::move(label), std::move(text)});
                    }
                }
            } catch (const std::exception& error) {
                // A damaged optional information dictionary must not prevent
                // browsing pages or extracting otherwise valid attachments.
                info.metadataError = error.what();
            }

            info.attachments.reserve(entries_.size());

            for (const auto& entry : entries_) info.attachments.push_back(entry.info);

            return info;
        } catch (...) {
            close();
            throw;
        }

    }

    void PdfDocument::addFileSpec(QPDFObjectHandle spec, std::string fallbackName, std::string origin)
    {
        if (!spec.isDictionary()) return;
        if (std::ranges::any_of(entries_, [&](const auto& item) { return item.fileSpec.isSameObjectAs(spec); })) {
            return;
        }

        auto helper = QPDFFileSpecObjectHelper(spec);
        auto filename = helper.getFilename();
        if (filename.empty()) filename = std::move(fallbackName);
        if (filename.empty()) filename = "attachment-" + std::to_string(entries_.size() + 1);

        auto stream = helper.getEmbeddedFileStream();
        const auto valid = stream.isStream();
        auto relationship = nameValue(spec.getKey("/AFRelationship"));
        auto description = helper.getDescription();
        std::string mime;
        std::int64_t size = -1;

        if (valid) {
            auto dict = stream.getDict();
            mime = nameValue(dict.getKey("/Subtype"));

            auto params = dict.getKey("/Params");
            if (params.isDictionary()) {
                auto value = params.getKey("/Size");
                if (value.isInteger() && value.getIntValue() >= 0) size = value.getIntValue();
            }
        }

        // Some writers duplicate the same file specification under /Names and /AF.
        if (valid && std::ranges::any_of(entries_, [&](const auto& item) {
            return item.info.extractable && item.stream.isSameObjectAs(stream) && item.info.filename == filename;
        })) return;

        entries_.push_back({
            .info = {
                .id = static_cast<int>(entries_.size()),
                .filename = filename,
                .description = std::move(description),
                .mime = std::move(mime),
                .relationship = std::move(relationship),
                .origin = std::move(origin),
                .sizeBytes = size,
                .extractable = valid
            },
            .stream = stream,
            .fileSpec = spec
        });

    }

    void PdfDocument::catalogAttachments()
    {
        // Primary source: the conventional document attachment name tree.
        auto& helper = QPDFEmbeddedFileDocumentHelper::get(*pdf_);
        for (const auto& [key, fileSpec] : helper.getEmbeddedFiles())
        {
            addFileSpec(fileSpec->getObjectHandle(), key, "Embedded file");
        }

        // Inspect reachable PDF objects for associated files and attachment annotations.
        // PDF object graphs can contain cycles (e.g. /Pages <-> /Parent).
        // Only dictionary metadata is examined, never decoded page/image streams.
        std::vector<QPDFObjectHandle> pending{pdf_->getRoot()};
        std::set<QPDFObjGen> visited;
        while (!pending.empty()) {
            auto object = std::move(pending.back());
            pending.pop_back();

            if (object.isIndirect() && !visited.insert(object.getObjGen()).second) continue;
            if (object.isStream()) object = object.getDict();

            if (object.isArray()) {
                for (auto& child : object.getArrayAsVector()) pending.push_back(child);
                continue;
            }
            if (!object.isDictionary()) continue;

            auto af = object.getKey("/AF");
            if (af.isArray()) {
                for (auto& spec : af.getArrayAsVector()) addFileSpec(spec, {}, "Associated file");
            }

            auto subtype = object.getKey("/Subtype");
            if (subtype.isName() && subtype.getName() == "/FileAttachment") {
                addFileSpec(object.getKey("/FS"), {}, "Page attachment");
            }
            if (object.getKey("/EF").isDictionary()) addFileSpec(object, {}, "File specification");

            for (const auto& [key, child] : object.getDictAsMap())
            {
                pending.push_back(child);
            }
        }

    }

    const AttachmentEntry& PdfDocument::entry(int id) const
    {
        if (!pdf_ || id < 0 || static_cast<std::size_t>(id) >= entries_.size()) {
            throw std::runtime_error("Attachment no longer exists");
        }

        return entries_[static_cast<std::size_t>(id)];
    }

    const AttachmentInfo& PdfDocument::attachment(int id) const
    {
        return entry(id).info;
    }

    std::string PdfDocument::decode(int id, std::size_t limit) const
    {
        const auto& item = entry(id);
        if (!item.info.extractable) throw std::runtime_error("Attachment has no embedded file stream");

        auto stream = item.stream;
        BoundedSink sink(limit);
        if (!stream.pipeStreamData(&sink, 0, qpdf_dl_generalized)) {
            throw std::runtime_error("Unable to decode PDF attachment");
        }

        return std::move(sink.data);
    }

    AttachmentPreview PdfDocument::preview(int id) const
    {
        auto data = decode(id, maxPreviewBytes);
        return {toHex(data), data.size()};
    }

    std::string PdfDocument::readXmpHex() const
    {
        if (!pdf_) throw std::runtime_error("No PDF document is open");
        auto stream = pdf_->getRoot().getKey("/Metadata");
        if (!stream.isStream()) throw std::runtime_error("This PDF has no document XMP metadata");

        // QPDF resolves the stream, decryption and PDF stream filters. Return
        // every decoded byte intact, without assuming an XML character encoding.
        BoundedSink sink(maxXmpBytes, "Decoded XMP metadata exceeds the 16 MiB limit");
        if (!stream.pipeStreamData(&sink, 0, qpdf_dl_generalized)) {
            throw std::runtime_error("Unable to decode the XMP metadata stream");
        }

        return toHex(sink.data);
    }

    std::filesystem::path PdfDocument::extract(int id, const std::filesystem::path& directory, std::string_view filename) const
    {
        const auto& info = attachment(id);
        const auto data = decode(id, maxAttachmentBytes);

        return writeExclusive(directory, safeFilename(info, filename), data);
    }

}
