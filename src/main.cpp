//
// Created by Saadat Baig on 19.12.26.
//
#include "api/service_registry.h"

#include <saucer/smartview.hpp>
#include <saucer/embedded/all.hpp>


namespace
{
    coco::stray start(saucer::application* app)
    {
        PDFAid::API::ServiceRegistry services{app};

        auto window = saucer::window::create(app).value();
        auto webview = saucer::smartview::create({.window = window});

        window->set_title("PDFAid");
        window->set_size({1280, 720});

        services.bind(*webview);

        webview->embed(saucer::embedded::all());
        webview->serve("/index.html");

        window->show();
        co_await app->finish();
    }

}


int main()
{
    return saucer::application::create({
        .id = "software.baig.oss.pdfaid"
    })->run(start);
}
