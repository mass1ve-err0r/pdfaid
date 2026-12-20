//
// Created by Saadat Baig on 19.12.26.
//
#include "bindings.h"
#include "picker_path.h"
#include "corepdf/pdf_document.h"

#include <filesystem>
#include <string>


namespace
{
    std::string utf8Path(const std::filesystem::path& path)
    {
        const auto bytes = path.u8string();
        return {reinterpret_cast<const char*>(bytes.data()), bytes.size()};
    }
}

namespace PDFAid::API::Bindings
{
    void bindNativeFunctions(saucer::smartview &webview, saucer::modules::desktop &desktop, CorePDF::PdfDocument &document, std::mutex &documentMutex)
    {
        using saucer::modules::picker::type;

        webview.expose("pickDocument", [&desktop, &document, &documentMutex]() -> CorePDF::PickedDocument {
            auto picked = desktop.pick<type::file>(saucer::modules::picker::options{});
            if (!picked || picked->empty()) return {};

            const auto path = localPickerPath(*picked);
            std::scoped_lock lock(documentMutex);

            return {utf8Path(path.filename()), document.loadFile(path)};
        });

        webview.expose("readDocument", [&document, &documentMutex](std::size_t offset, std::size_t length) {
            std::scoped_lock lock(documentMutex);
            return document.readHex(offset, length);
        });

        webview.expose("beginDocument", [&document, &documentMutex](std::size_t size) {
            std::scoped_lock lock(documentMutex);
            document.begin(size);
        });

        webview.expose("appendDocument", [&document, &documentMutex](const std::string& hex) {
            std::scoped_lock lock(documentMutex);
            document.appendHex(hex);
        });

        webview.expose("finishDocument", [&document, &documentMutex](const std::string& password) {
            std::scoped_lock lock(documentMutex);
            return document.finish(password);
        });

        webview.expose("closeDocument", [&document, &documentMutex] {
            std::scoped_lock lock(documentMutex);
            document.close();
        });

        webview.expose("readXmp", [&document, &documentMutex] {
            std::scoped_lock lock(documentMutex);
            return document.readXmpHex();
        });

        webview.expose("previewAttachment", [&document, &documentMutex](int id) {
            std::scoped_lock lock(documentMutex);
            return document.preview(id);
        });

        webview.expose("extractAttachment", [&desktop, &document, &documentMutex](int id, const std::string& filename) {
            auto destination = desktop.pick<type::folder>(saucer::modules::picker::options{});
            if (!destination || destination->empty()) return std::string{}; // Picker dismissed.

            const auto directory = localPickerPath(*destination);
            std::scoped_lock lock(documentMutex);

            return utf8Path(document.extract(id, directory, filename));
        });
    }

}
