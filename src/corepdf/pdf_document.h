//
// Created by Saadat Baig on 19.12.26.
//
#pragma once

#include <qpdf/QPDF.hh>
#include "pdf_types.h"

#include <cstddef>
#include <filesystem>
#include <memory>
#include <string>
#include <string_view>
#include <vector>


namespace PDFAid::CorePDF
{
    class PdfDocument {
    public:
        static constexpr std::size_t maxPdfBytes = 256 * 1024 * 1024;
        static constexpr std::size_t maxAttachmentBytes = 64 * 1024 * 1024;
        static constexpr std::size_t maxPreviewBytes = 1024 * 1024;
        static constexpr std::size_t maxXmpBytes = 16 * 1024 * 1024;
        static constexpr std::size_t chunkBytes = 256 * 1024;

        [[nodiscard]] std::size_t loadFile(const std::filesystem::path& path);
        [[nodiscard]] std::string readHex(std::size_t offset, std::size_t length) const;
        void begin(std::size_t expectedBytes);
        void appendHex(std::string_view hex);
        [[nodiscard]] DocumentInfo finish(const std::string& password = {});
        void close() noexcept;

        [[nodiscard]] const AttachmentInfo& attachment(int id) const;
        [[nodiscard]] AttachmentPreview preview(int id) const;
        [[nodiscard]] std::string readXmpHex() const;
        [[nodiscard]] std::filesystem::path extract(int id, const std::filesystem::path& directory, std::string_view filename = {}) const;

    private:
        // The buffer must outlive the QPDF instance; processMemoryFile uses it lazily.
        std::string bytes_;
        std::unique_ptr<QPDF> pdf_;
        std::vector<AttachmentEntry> entries_;
        std::size_t expectedBytes_ = 0;

        void addFileSpec(QPDFObjectHandle spec, std::string fallbackName, std::string origin);
        void catalogAttachments();
        [[nodiscard]] const AttachmentEntry& entry(int id) const;
        [[nodiscard]] std::string decode(int id, std::size_t limit) const;
    };

}
