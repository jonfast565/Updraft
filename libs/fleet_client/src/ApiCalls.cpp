#include "updraft/fleet_client/ApiCalls.h"

#include "updraft/base/Url.h"

namespace updraft::fleet_client
{

using base::Json;

ApiCalls::~ApiCalls()
{
    for (const auto& c : m_calls)
    {
        c->abort();
    }
}

std::string ApiCalls::checkServer(const std::string& base)
{
    const auto url = base::Url::parse(base);

    const bool local = url && url->scheme() == "http" && (url->host() == "127.0.0.1" || url->host() == "localhost");
    if (!url || !url->hasAuthority() || url->host().empty() || !(url->scheme() == "https" || local))
    {
        return "The server address must be an https URL.";
    }

    if (!url->userInfo().empty())
    {
        return "The server address must not contain a user name or password.";
    }

    return {};
}

Json ApiCalls::objectOf(const std::string& body)
{
    auto parsed = Json::parse(body);
    return parsed && parsed->isObject() ? std::move(*parsed) : Json::Object();
}

void ApiCalls::send(const Call& c, Done done)
{
    const auto base = base::Url::parse(c.base);
    const auto url = base ? base::Url::resolve(*base, c.path) : std::nullopt;

    if (!url)
    {
        if (done)
        {
            done(0, Json::Object());
        }

        return;
    }

    io::HttpRequest request;
    request.method = c.method;
    request.url = url->toString();

    if (c.method != "DELETE")
    {
        request.body = c.body; // Qt announces a DELETE's body and then does not send it
    }

    request.timeoutMs = 15000;
    request.setHeader("Content-Type", "application/json");

    if (!c.token.empty())
    {
        request.setHeader("Authorization",
                          "Bearer " + c.token); // backends never follow a redirect: the token goes here only
    }

    if (c.background)
    {
        request.setHeader("X-Updraft-Background", "1");
    }

    struct State
    {
        int status = 0;
        std::string body;
        std::weak_ptr<io::HttpCall> call; // m_calls owns it: the call's handlers hold this state, so no cycle
        bool done = false;
    };

    constexpr std::size_t kMostAnswer = 64 * 1024 * 1024;
    auto st = std::make_shared<State>();
    io::HttpClient::Handlers handlers;
    handlers.onResponse = [st](const io::HttpResponse& resp)
    {
        st->status = resp.status;
        return true;
    };

    handlers.onData = [st](std::string_view chunk)
    {
        if (st->body.size() + chunk.size() <= kMostAnswer)
        {
            st->body.append(chunk);
            return true;
        }

        st->status = 0; // as if it had not answered
        st->body.clear();
        return false;
    };

    handlers.onDone = [this, st, done = std::move(done), alive = std::weak_ptr<bool>(m_alive)](const base::Error*)
    {
        if (alive.expired())
        {
            return;
        }

        st->done = true;
        m_calls.erase(st->call.lock());

        if (done)
        {
            done(st->status, objectOf(st->body));
        }
    };

    auto call = m_http.send(std::move(request), std::move(handlers));
    st->call = call;

    if (call && !st->done)
    {
        m_calls.insert(std::move(call)); // a backend may have finished it already
    }
}

} // namespace updraft::fleet_client
