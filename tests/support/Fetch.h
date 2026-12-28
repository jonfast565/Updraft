// +--------------------------------------------------------------------------------------------------+
// | File:        Fetch.h                                                                             |
// | Description: One HTTP request run to its end on curl with its own event loop, signed for         |
// |              machines if set up.                                                                 |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
// One HTTP request, run to its end on curl and an event loop of its own: for a server that serves on its own thread
// (the fleet server), from any suite. The answer is the status and the whole body; a failed exchange is status 0.
#include "updraft/io/EventLoop.h"
#include "updraft/io_curl/CurlHttpClient.h"

#include <chrono>
#include <string>
#include <vector>

namespace updraft::test
{

class Fetch
{
public:
    struct Answer
    {
        int status = 0;
        std::string body;
    };

    // Signs what goes to a fleet server's /v1/ (TestMachines). A plain pointer: suites without machines link nothing
    // for it.
    inline static std::string (*sign)(const std::string& method, const std::string& url, const std::string& body,
                                      const std::string& given) = nullptr;

    static Answer run(io::HttpRequest request, int timeoutMs = 15000)
    {
        if (sign && request.url.find("/v1/") != std::string::npos)
        {
            if (const std::string signature =
                    sign(request.method, request.url, request.body, request.header("Authorization"));
                !signature.empty())
            {
                request.setHeader("Authorization", signature);
            }
        }

        io::EventLoop loop;
        io::CurlHttpClient http(loop);
        Answer answer;
        io::HttpClient::Handlers handlers;

        handlers.onResponse = [&](const io::HttpResponse& r)
        {
            answer.status = r.status;
            return true;
        };

        handlers.onData = [&](std::string_view chunk)
        {
            answer.body += chunk;
            return true;
        };

        handlers.onDone = [&](const base::Error* e)
        {
            if (e)
            {
                answer.status = 0;
            }

            loop.stop();
        };

        auto call = http.send(std::move(request), std::move(handlers));

        const auto callback = [&]
        {
            loop.stop();
        };

        const auto timer = loop.after(std::chrono::milliseconds(timeoutMs), callback);

        loop.run();
        loop.cancel(timer);
        return answer;
    }

    // method, URL and body, with "Authorization: Bearer <token>" when a token is given
    static Answer run(const std::string& method, const std::string& url, const std::string& token,
                      const std::string& body = {}, const std::string& contentType = "application/json")
    {
        io::HttpRequest request;
        request.method = method;
        request.url = url;
        request.body = body;

        if (!contentType.empty())
        {
            request.setHeader("Content-Type", contentType);
        }

        if (!token.empty())
        {
            request.setHeader("Authorization", "Bearer " + token);
        }

        return run(std::move(request));
    }
};

} // namespace updraft::test
