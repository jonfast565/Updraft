#include "updraft/accounts/BoundedFetch.h"

#include "updraft/io/EventLoop.h"
#include "updraft/io_curl/CurlHttpClient.h"

#include <functional>

namespace updraft::accounts
{

using namespace std::chrono_literals;

BoundedFetch::Reply BoundedFetch::run(io::HttpRequest request, const Limits& limits, const std::atomic<bool>* stop)
{
    io::EventLoop loop;
    io::CurlHttpClient client(loop);
    Reply reply;
    std::string problem;

    const auto give_up = [&](const char* why)
    {
        if (problem.empty())
        {
            problem = why;
        }

        loop.stop();
    };

    io::HttpClient::Handlers handlers;

    handlers.onResponse = [&](const io::HttpResponse& r)
    {
        reply.status = r.status;
        return true;
    };

    handlers.onData = [&](std::string_view chunk)
    {
        if (reply.body.size() + chunk.size() > limits.bytes)
        {
            problem = "the answer is too large";
        }
        else
        {
            reply.body.append(chunk);
        }

        return problem.empty();
    };

    handlers.onDone = [&](const base::Error* e)
    {
        if (e && problem.empty())
        {
            problem = "no answer";
        }

        loop.stop();
    };

    std::function<void()> watch = [&]
    {
        if (stop && *stop)
        {
            return give_up("stopped");
        }

        loop.after(100ms, watch);
    };

    const auto callback = [&]
    {
        give_up("no answer in time");
    };

    loop.after(limits.total, callback);
    watch();
    request.timeoutMs = int(limits.total.count());

    const auto call = client.send(std::move(request), std::move(handlers));

    loop.run();

    if (!problem.empty() && call)
    {
        call->abort();
    }

    if (problem.empty() && reply.status >= 300 && reply.status < 400)
    {
        problem = "a redirect";
    }

    return problem.empty() ? reply : Reply{ 0, {}, problem };
}

} // namespace updraft::accounts
