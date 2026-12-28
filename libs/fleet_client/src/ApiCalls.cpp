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

io::HttpRequest ApiCalls::requestFor(const Call& call, const std::string& url)
{
    io::HttpRequest request;
    request.method = call.method;
    request.url = url;

    if (call.method != "DELETE")
    {
        request.body = call.body; // Qt announces a DELETE's body and then does not send it
    }

    request.timeoutMs = 15000;
    request.setHeader("Content-Type", "application/json");

    if (!call.token.empty())
    {
        request.setHeader("Authorization",
                          "Bearer " + call.token); // backends never follow a redirect: the token goes here only
    }

    if (call.background)
    {
        request.setHeader("X-Updraft-Background", "1");
    }

    return request;
}

io::HttpClient::Handlers ApiCalls::collecting(const std::shared_ptr<State>& state)
{
    io::HttpClient::Handlers handlers;

    handlers.onResponse = [state](const io::HttpResponse& response)
    {
        state->status = response.status;
        return true;
    };

    handlers.onData = [state](std::string_view chunk)
    {
        if (state->body.size() + chunk.size() <= kMostAnswer)
        {
            state->body.append(chunk);
            return true;
        }

        state->status = 0; // as if it had not answered
        state->body.clear();
        return false;
    };

    return handlers;
}

void ApiCalls::send(const Call& request, Done done)
{
    const auto base = base::Url::parse(request.base);
    const auto url = base ? base::Url::resolve(*base, request.path) : std::nullopt;

    if (!url)
    {
        if (done)
        {
            done(0, Json::Object());
        }

        return;
    }

    auto state = std::make_shared<State>();
    io::HttpClient::Handlers handlers = collecting(state);

    handlers.onDone = [this, state, done = std::move(done), alive = std::weak_ptr<bool>(m_alive)](const base::Error*)
    {
        if (alive.expired())
        {
            return;
        }

        state->done = true;
        m_calls.erase(state->call.lock());

        if (done)
        {
            done(state->status, objectOf(state->body));
        }
    };

    auto call = m_http.send(requestFor(request, url->toString()), std::move(handlers));

    state->call = call;

    if (call && !state->done)
    {
        m_calls.insert(std::move(call)); // a backend may have finished it already
    }
}

} // namespace updraft::fleet_client
