#include "updraft/agent/Joining.h"

#include <utility>

namespace updraft::agent
{

using base::Json;

namespace
{

constexpr int kTimeoutMs = 30000;
constexpr std::size_t kMaxAnswer = 64 * 1024;

}

Joining::Joining(MachineIdentity& identity, std::unique_ptr<io::HttpClient> http, std::string reportUrl,
                 std::string userAgent)
    : m_identity(identity),
      m_http(std::move(http)),
      m_url(std::move(reportUrl)),
      m_userAgent(std::move(userAgent))
{}

std::string Joining::beside(const std::string& path) const
{
    const auto at = m_url.rfind("/v1/");

    return at == std::string::npos ? std::string() : m_url.substr(0, at) + path;
}

void Joining::join(const std::string& codeText, const std::string& machine, Done done)
{
    std::string why;
    const auto code = EnrollCode::parse(codeText, &why);
    const auto body = code ? m_identity.join(*code, machine, &why) : std::nullopt;

    if (!body)
    {
        return done({ false, "code", why });
    }

    auto take = [this, machine](const Json& answer, std::string* w)
    {
        return m_identity.accepted(answer, machine, w);
    };

    send(beside("/v1/enroll"), *body, {}, std::move(take), std::move(done));
}

void Joining::renewIfDue(base::TimePoint now, Done done)
{
    if (m_busy)
    {
        return;
    }

    std::string why;
    const auto body = m_identity.renewal(now, &why);

    if (!body && !why.empty())
    {
        return done({ false, "save", why });
    }

    if (!body)
    {
        return;
    }

    const std::string url = beside("/v1/renew");

    const auto take = [this](const Json& answer, std::string* w)
    {
        return m_identity.renewed(answer, w);
    };

    send(url, *body, m_identity.authorization("POST", url, body->dump()), take, std::move(done));
}

void Joining::send(const std::string& url, const Json& body, const std::string& authorization,
                   std::function<bool(const Json&, std::string*)> take, Done done)
{
    if (url.empty())
    {
        return done({ false, "address", "report.url must end in /v1/report" });
    }

    io::HttpRequest req;
    req.method = "POST";
    req.url = url;
    req.body = body.dump();
    req.timeoutMs = kTimeoutMs;

    req.setHeader("Content-Type", "application/json");
    req.setHeader("User-Agent", m_userAgent);

    if (!authorization.empty())
    {
        req.setHeader("Authorization", authorization);
    }

    m_busy = true;

    auto reply = std::make_shared<std::pair<int, std::string>>(0, std::string());
    io::HttpClient::Handlers handlers;

    handlers.onResponse = [reply](const io::HttpResponse& r)
    {
        reply->first = r.status;
        return true;
    };

    handlers.onData = [reply](std::string_view chunk)
    {
        reply->second.append(chunk);
        return reply->second.size() <= kMaxAnswer;
    };

    handlers.onDone = [this, reply, take = std::move(take), done = std::move(done)](const base::Error* e)
    {
        m_busy = false;

        const Json answer = Json::parse(reply->second).value_or(Json());
        std::string why = answer["message"].asString();

        if (reply->first == 200 && !e && take(answer, &why))
        {
            return done({ true, {}, {} });
        }

        if (reply->first == 0)
        {
            why = e ? e->message : "no answer";
        }

        done({ false, answer["code"].asString(), why });
    };

    m_http->send(std::move(req), std::move(handlers));
}

} // namespace updraft::agent
