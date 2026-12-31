#include "AuditExport.h"

#include "SystemLog.h"
#include "updraft/base/Url.h"

#include <utility>

using namespace updraft;

std::string AuditExport::problem(const Options& o)
{
    if (o.syslog && !o.syslogWrite && !SystemLog::available())
    {
        return "--syslog: this platform has no syslog";
    }

    return o.webhookUrl.empty() ? std::string() : Webhook::problem(o.webhookUrl, o.webhookSecret);
}

void AuditExport::start()
{
    if (!m_opt.webhookUrl.empty())
    {
        m_http = std::make_unique<io::CurlHttpClient>(m_loop);

        const auto url = base::Url::parse(m_opt.webhookUrl);
        if (url && url->scheme() == "http")
        {
            const auto resolver = [](const std::string&)
            {
                return io::ProxyChoice::direct();
            };

            m_http->setProxyResolver(resolver); // this machine: never through a proxy
        }

        Webhook::Options options = m_opt.webhook;
        options.url = m_opt.webhookUrl;
        options.secret = m_opt.webhookSecret;

        options.dropped = [this](const std::string& why)
        {
            lost(why);
        };

        m_webhook = std::make_unique<Webhook>(m_loop, *m_http, std::move(options));
    }

    if (m_opt.syslog && !m_opt.syslogWrite)
    {
        m_opt.syslogWrite = &SystemLog::write;
    }

    const auto work = [this]
    {
        m_loop.run();
    };

    m_thread = std::thread(work);
}

AuditExport::~AuditExport()
{
    if (!m_thread.joinable())
    {
        return;
    }

    m_loop.stop();
    m_thread.join();
}

void AuditExport::offer(const fleet::AuditEntry& e)
{
    std::string line = e.toJson().dump();
    {
        std::lock_guard lock(m_lock);

        if (m_inbox.size() >= m_opt.webhook.queue)
        {
            ++m_dropped;
            m_reason = "the queue is full";
            return;
        }

        m_inbox.push_back(std::move(line));
    }

    const auto path = [this]
    {
        drain();
    };

    m_loop.post(path);
}

void AuditExport::drain()
{
    std::deque<std::string> lines;

    {
        std::lock_guard lock(m_lock);

        lines.swap(m_inbox);
    }

    for (std::string& line : lines)
    {
        if (m_opt.syslog)
        {
            m_opt.syslogWrite(line);
        }

        if (m_webhook)
        {
            m_webhook->post(std::move(line));
        }
    }
}

void AuditExport::lost(const std::string& reason)
{
    std::lock_guard lock(m_lock);

    ++m_dropped;
    m_reason = reason;
}

std::int64_t AuditExport::takeDropped(std::string* reason)
{
    std::lock_guard lock(m_lock);
    *reason = m_reason;

    return std::exchange(m_dropped, 0);
}
