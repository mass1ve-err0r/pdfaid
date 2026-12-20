//
// Created by Saadat Baig on 19.12.26.
//
#pragma once

#include <saucer/smartview.hpp>
#include <saucer/modules/desktop.hpp>

#include "corepdf/pdf_document.h"

#include <mutex>


namespace PDFAid::API
{
    class ServiceRegistry {
    public:
        explicit ServiceRegistry(saucer::application *app);
        void bind(saucer::smartview &webview);

    private:
        saucer::modules::desktop desktop;
        CorePDF::PdfDocument document;
        std::mutex documentMutex;
    };

}
