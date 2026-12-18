#pragma once
#include "updraft/io/Http.h"

#include <QByteArray>
#include <QString>

#include <functional>
#include <string_view>

// A blocking HTTP exchange for the command-line tools: runs one request (and its redirects, when asked) to the end on
// a local event loop.
class HttpSync {
public:
    struct Reply {
        int status = 0;         // 0: no answer (error says why)
        QByteArray body;        // empty when onChunk took the body
        QString error;
    };
    struct Options {
        bool followRedirects = false;   // through net::checkRedirect: http(s) only, never https -> http; the
                                        // Authorization header is dropped when a hop leaves the first origin
        std::function<void(const updraft::io::HttpResponse &)> onHead;
        std::function<bool(std::string_view)> onChunk;   // streams the body instead of keeping it; false stops (error set)
    };
    static Reply run(updraft::io::HttpRequest request, const Options &options);
    static Reply run(updraft::io::HttpRequest request) { return run(std::move(request), Options{}); }

private:
    static constexpr int kMaxHops = 10;
};
