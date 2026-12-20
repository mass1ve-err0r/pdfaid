//
// Created by Saadat Baig on 19.12.26.
//
#pragma once

#include <filesystem>
#include <stdexcept>
#include <string>
#include <string_view>


namespace PDFAid::API
{
    // Cocoa picker results may be NSURL file URLs instead of native paths.
    inline std::filesystem::path localPickerPath(const std::filesystem::path& picked)
    {
        const auto raw = picked.u8string();
        if (raw.empty() || raw.find(u8'\0') != std::u8string::npos) {
            throw std::invalid_argument("Invalid picker path");
        }

        std::u8string_view url(raw);
        if (!url.starts_with(u8"file://")) return picked;
        url.remove_prefix(7);

        if (url.starts_with(u8"localhost/")) url.remove_prefix(9);
        if (!url.starts_with(u8'/')) {
            throw std::invalid_argument("Unsupported non-local file URL");
        }

        const auto hex = [](char8_t c) -> int {
            if (c >= u8'0' && c <= u8'9') return c - u8'0';
            if (c >= u8'a' && c <= u8'f') return c - u8'a' + 10;
            if (c >= u8'A' && c <= u8'F') return c - u8'A' + 10;
            return -1;
        };

        std::u8string decoded;
        decoded.reserve(url.size());
        for (std::size_t i = 0; i < url.size(); ++i)
        {
            if (url[i] != u8'%') {
                decoded += url[i];
                continue;
            }
            if (i + 2 >= url.size()) throw std::invalid_argument("Malformed file URL");

            const auto high = hex(url[i + 1]);
            const auto low = hex(url[i + 2]);
            if (high < 0 || low < 0 || (high == 0 && low == 0)) {
                throw std::invalid_argument("Malformed file URL");
            }

            decoded += static_cast<char8_t>((high << 4) | low);
            i += 2;
        }

#ifdef _WIN32
        // file:///C:/... -> C:/...
        if (decoded.size() >= 3 && decoded[0] == u8'/' && decoded[2] == u8':') {
            decoded.erase(0, 1);
        }
#endif
        return std::filesystem::path(decoded);
    }

}
