#include "HttpSync.h"

#include "updraft/base/Redirect.h"
#include "updraft/io/EventLoop.h"
#include "updraft/io_curl/CurlHttpClient.h"

using namespace updraft;

HttpSync::Hop HttpSync::once(io::HttpClient& client, io::EventLoop& loop, const io::HttpRequest& request,
                             const Options& options)
{
    Hop hop;
    bool stopped = false;
    io::HttpClient::Handlers handlers;

    handlers.onResponse = [&](const io::HttpResponse& r)
    {
        hop.head = r;
        hop.reply.status = r.status;

        if (options.onHead && !isRedirect(r.status))
        {
            options.onHead(r);
        }

        return true;
    };

    handlers.onData = [&](std::string_view chunk)
    {
        if (isRedirect(hop.head.status))
        {
            return true; // a redirect's body is not the answer
        }

        if (!options.onChunk)
        {
            hop.reply.body.append(chunk);
            return true;
        }

        stopped = !options.onChunk(chunk);
        return !stopped;
    };

    handlers.onDone = [&](const base::Error* e)
    {
        if (e && !stopped)
        {
            hop.reply.error = e->message;
        }

        loop.stop();
    };

    const auto call = client.send(request, std::move(handlers));

    loop.run();

    if (stopped)
    {
        hop.reply.error = "stopped";
    }

    return hop;
}

HttpSync::Reply HttpSync::run(io::HttpRequest request, const Options& options)
{
    io::EventLoop loop;
    io::CurlHttpClient client(loop);
    const std::string origin = request.url;
    for (int hops = 0;; ++hops)
    {
        Hop hop = once(client, loop, request, options);
        const std::string location = hop.head.header("Location");

        if (!options.followRedirects || !isRedirect(hop.reply.status) || location.empty() || !hop.reply.error.empty())
        {
            return hop.reply;
        }

        if (hops >= base::Redirect::kMaxHops)
        {
            return Reply
            {
                hop.reply.status,
                {},
                "too many redirects"
            };
        }

        const auto checked = base::Redirect::check(origin, hop.head.url, location);

        if (!checked.allowed)
        {
            return Reply
            {
                hop.reply.status,
                {},
                checked.reason
            };
        }

        request.url = checked.target;

        if (checked.stripAuth)
        {
            request.setHeader("Authorization", "");
        }
    }
}
