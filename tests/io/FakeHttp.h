// +--------------------------------------------------------------------------------------------------+
// | File:        FakeHttp.h                                                                          |
// | Description: An HttpClient the test drives by hand: it keeps the handlers and says whether the   |
// |              call was aborted.                                                                   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/io/HttpCall.h"
#include "updraft/io/HttpClient.h"

#include <cstring>
#include <string>

using namespace updraft::io;

// An HttpClient the test drives by hand: it keeps the handlers and says whether the call was aborted.
class FakeHttp : public HttpClient
{
public:
    struct Call : HttpCall
    {
        Handlers h;
        bool aborted = false;

        void abort() override { aborted = true; }

        std::size_t available() const override { return 0; }

        std::string read(std::size_t) override { return {}; }

        bool timedOut() const override { return false; }
    };

    std::shared_ptr<HttpCall> send(HttpRequest request, Handlers handlers) override
    {
        last = std::make_shared<Call>();
        last->h = std::move(handlers);
        urls.push_back(request.url);
        return last;
    }

    // Completes the last call (status 200 and `body`) unless it was aborted.
    void complete(const std::string& body, int status = 200);

    std::shared_ptr<Call> last;
    std::vector<std::string> urls;
};
