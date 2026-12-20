//
// Created by Saadat Baig on 19.12.26.
//
#pragma once

#include <qpdf/QPDFObjectHandle.hh>

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>


namespace PDFAid::CorePDF
{
    struct AttachmentInfo
    {
        int id;
        std::string filename;
        std::string description;
        std::string mime;
        std::string relationship;
        std::string origin;
        std::int64_t sizeBytes; // Declared decoded size; -1 if unavailable.
        bool extractable;
    };

    struct MetadataEntry
    {
        std::string key;
        std::string value;
    };

    struct DocumentInfo
    {
        std::string pdfVersion;
        int pageCount;
        std::vector<AttachmentInfo> attachments;
        bool encrypted{};
        bool linearized{};
        bool hasXmp{};
        std::vector<MetadataEntry> metadata{};
        std::string metadataError{};
    };

    struct AttachmentPreview
    {
        std::string hex;
        std::size_t sizeBytes;
    };

    struct AttachmentEntry
    {
        AttachmentInfo info;
        QPDFObjectHandle stream;
        QPDFObjectHandle fileSpec;
    };

    struct PickedDocument
    {
        std::string filename;
        std::size_t size;
    };

}
