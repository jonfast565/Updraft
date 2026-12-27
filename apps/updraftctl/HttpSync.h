// +--------------------------------------------------------------------------------------------------+
// | File:        HttpSync.h                                                                          |
// | Description: A blocking HTTP exchange for the command-line tools: runs one request (and its      |
// |              redirects, when asked) to the end on a local io::EventLoop with the curl backend.   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/io/EventLoop.h"
#include "updraft/io/HttpClient.h"
#include "updraft/io/HttpRequest.h"
#include "updraft/io/HttpResponse.h"

#include <functional>
#include <string>
#include <string_view>

// A blocking HTTP exchange for the command-line tools: runs one request (and its redirects, when asked) to the end on
// a local io::EventLoop with the curl backend.
class HttpSync
{
public:
    struct Reply
    {
        int status = 0;   // 0: no answer (error says why)
        std::string body; // empty when onChunk took the body
        std::string error;
    };

    struct Options
    {
        bool followRedirects = false; // through base::Redirect: http(s) only, never https -> http; the
                                      // Authorization header is dropped when a hop leaves the first origin
        std::function<void(const updraft::io::HttpResponse&)> onHead;
        std::function<bool(std::string_view)>
            onChunk; // streams the body instead of keeping it; false stops (error set)
    };

    static Reply run(updraft::io::HttpRequest request, const Options& options);

    static Reply run(updraft::io::HttpRequest request) { return run(std::move(request), Options{}); }

private:
    struct Hop
    {
        Reply reply;
        updraft::io::HttpResponse head;
    };

    static Hop once(updraft::io::HttpClient& client, updraft::io::EventLoop& loop,
                    const updraft::io::HttpRequest& request, const Options& options);

    static bool isRedirect(int status) { return status >= 300 && status < 400; }
};
