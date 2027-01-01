#include "updraft/agent/ReportOutbox.h"

#include <utility>

namespace updraft::agent
{

namespace
{

constexpr int kCap = 500;
constexpr int kBatch = 20;
constexpr int kTimeoutMs = 30000;

} // the cap leaves room for a script's streamed output

ReportOutbox::ReportOutbox(std::unique_ptr<Store> store, std::unique_ptr<io::HttpClient> http, Settings s, Hooks h)
    : m_store(std::move(store)),
      m_http(std::move(http)),
      m_settings(std::move(s)),
      m_hooks(std::move(h))
{}

ReportOutbox::~ReportOutbox() = default; // destroying the client aborts an upload in flight, silently

int ReportOutbox::room() const
{
    return enabled() ? kCap - m_store->count() : 0;
}

void ReportOutbox::queue(const std::string& record)
{
    if (enabled())
    {
        m_store->add(record, kCap);
    }
}

io::HttpRequest ReportOutbox::request(base::Json::Array reports) const
{
    io::HttpRequest req;
    req.method = "POST";
    req.url = m_settings.url;

    req.setHeader("Content-Type", "application/json");
    req.setHeader("User-Agent", m_settings.userAgent);
    req.timeoutMs = kTimeoutMs;
    req.newConnection = m_newConnections;

    base::Json body = base::Json::Object{};

    body.set("reports", std::move(reports));

    if (m_hooks.fields)
    {
        for (const auto& [key, value] : m_hooks.fields())
        {
            body.set(key, value);
        }
    }

    if (!m_settings.commands)
    {
        body.set("commands", false);
    }

    req.body = body.dump();

    if (m_hooks.authorization)
    {
        req.setHeader("Authorization", m_hooks.authorization(req.method, req.url, req.body));
    }

    return req;
}

void ReportOutbox::flush()
{
    if (!enabled() || m_inFlight)
    {
        return;
    }

    const auto batch = m_store->oldest(kBatch);
    base::Json::Array reports;
    std::vector<std::int64_t> ids;

    for (const auto& [id, text] : batch)
    {
        ids.push_back(id);

        const auto record = base::Json::parse(text);

        reports.push_back(record && record->isObject() ? *record : base::Json(base::Json::Object{}));
    }

    io::HttpRequest req = request(std::move(reports));

    if (m_hooks.authorization && req.header("Authorization").empty())
    {
        return;
    }

    m_inFlight = true;
    ++m_begun;

    // A 2xx status means the server took the reports, even if the answer is then cut short: keep that rule, or the
    // same reports would be sent twice.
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
        return true;
    };

    handlers.onDone = [this, reply, ids](const base::Error*)
    {
        onReply(reply->first, reply->second, ids);
    };

    m_http->send(std::move(req), std::move(handlers));
}

void ReportOutbox::flushFresh()
{
    m_again = m_inFlight;
    flush();
}

void ReportOutbox::onReply(int status, const std::string& answer, const std::vector<std::int64_t>& ids)
{
    m_inFlight = false;

    const bool taken = status >= 200 && status < 300;

    if (m_hooks.heard)
    {
        // Another computer that has this address by now may answer, too, but not like this.
        m_hooks.heard(taken || base::Json::parse(answer).value_or(base::Json())["ok"].isBool());
    }

    take(status, answer, ids);

    if (std::exchange(m_again, false) && taken)
    {
        flush();
    }

    if (!m_inFlight && m_hooks.settled)
    {
        m_hooks.settled(taken);
    }
}

void ReportOutbox::take(int status, const std::string& answer, const std::vector<std::int64_t>& ids)
{
    if (status >= 200 && status < 300)
    {
        m_retried = false;
        m_store->drop(ids);

        const base::Json doc = base::Json::parse(answer).value_or(base::Json());

        const base::Json& trust = doc["trust"];
        if (m_hooks.onTrust && trust.isObject())
        {
            m_hooks.onTrust(trust["file"].asString(), trust["signature"].asString(),
                            trust["roots"].asString()); // first: the rest may need it
        }

        if (m_hooks.taken)
        {
            m_hooks.taken(doc);
        }

        if (m_settings.commands && m_hooks.onCommands)
        {
            m_hooks.onCommands(doc["commands"]);
        }

        if (m_store->count() > 0)
        {
            flush();
        }

        return;
    }

    if (status == 400 || status == 413)
    {
        m_store->drop(ids);

        if (m_hooks.warn)
        {
            m_hooks.warn("report server refused " + std::to_string(ids.size()) + " report(s) (HTTP " +
                         std::to_string(status) + ")");
        }
    }

    const bool refused = status == 401 || status == 403 || status == 409;
    if (refused && m_hooks.refused && m_hooks.refused(base::Json::parse(answer).value_or(base::Json())) &&
        !std::exchange(m_retried, true))
    {
        return flush();
    }
    // otherwise (offline, refused, 5xx): keep them for the next check
}

} // namespace updraft::agent
