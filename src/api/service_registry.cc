//
// Created by Saadat Baig on 19.12.26.
//
#include "service_registry.h"
#include "bindings.h"


namespace PDFAid::API
{
    ServiceRegistry::ServiceRegistry(saucer::application *app): desktop(app) { }

    void ServiceRegistry::bind(saucer::smartview &webview)
    {
        Bindings::bindNativeFunctions(webview, desktop, document, documentMutex);
    }

}
