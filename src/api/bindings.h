//
// Created by Saadat Baig on 19.12.26.
//
#pragma once

#include <saucer/smartview.hpp>
#include <saucer/modules/desktop.hpp>

#include <mutex>


// fdecl
namespace PDFAid::CorePDF
{
    class PdfDocument;
}

namespace PDFAid::API::Bindings
{
    void bindNativeFunctions(saucer::smartview &webview, saucer::modules::desktop &desktop, CorePDF::PdfDocument &document, std::mutex &documentMutex);
}
