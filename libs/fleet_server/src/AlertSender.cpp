#include "AlertSender.h"

#include "updraft/base/Url.h"
#include "updraft/io/EventLoop.h"
#include "updraft/io_curl/CurlHttpClient.h"
#include "updraft/mail/Smtp.h"
#include "Webhook.h"

#include <algorithm>

using namespace updraft;

AlertSender::~AlertSender()
{
    m_thread.stop();
}

bool AlertSender::send(Job j)
{
    constexpr std::size_t kMost = 8; // one per receiver, and what admins try out
    std::lock_guard lock(m_lock);

    if (stopping() || m_jobs.size() >= kMost)
    {
        return false;
    }

    m_jobs.push_back(std::move(j));

    if (!m_thread.started())
    {
        const auto work = [this]
        {
            run();
        };

        m_thread.start(work);
    }

    m_thread.wakeUp();
    return true;
}

std::optional<AlertSender::Job> AlertSender::next()
{
    const std::lock_guard lock(m_lock);

    if (m_jobs.empty())
    {
        return std::nullopt;
    }

    Job job = std::move(m_jobs.front());

    m_jobs.pop_front();
    return job;
}

void AlertSender::run()
{
    while (!stopping())
    {
        const std::optional<Job> job = next();

        if (!job)
        {
            m_thread.waitForWake(std::chrono::hours(1));
            continue;
        }

        const std::string why = deliver(*job);

        if (stopping())
        {
            return;
        }

        job->done(why);
    }
}

std::string AlertSender::deliver(const Job& j)
{
    if (j.webhook)
    {
        return post(j);
    }

    const auto most =
        j.waitedFor ? std::min<std::chrono::milliseconds>(m_opt.timeout, std::chrono::seconds(12)) : m_opt.timeout;
    const auto& otherMail = j.to.mail;
    using Security = mail::Smtp::Security;
    const Security how = otherMail.security == "tls"    ? Security::Tls
                         : otherMail.security == "none" ? Security::None
                                                        : Security::StartTls;

    const auto body = [this]
    {
        return stopping().load();
    };

    return mail::Smtp::send(
        { otherMail.server, otherMail.port, how, otherMail.user, otherMail.password, m_opt.caFile, most }, j.mail,
        body);
}

std::string AlertSender::post(const Job& j)
{
    io::EventLoop loop;
    io::CurlHttpClient http(loop);

    if (const auto url = base::Url::parse(j.to.webhook.url); url && url->scheme() == "http")
    {
        const auto resolver = [](const std::string&)
        {
            return io::ProxyChoice::direct();
        };

        http.setProxyResolver(resolver);
    }

    if (!m_opt.caFile.empty())
    {
        http.setCaFile(m_opt.caFile);
    }

    std::string why = "stopped";
    Webhook::Options options;
    options.url = j.to.webhook.url;
    options.secret = j.to.webhook.secret;
    options.attempts = 1;
    options.timeout = std::min<std::chrono::milliseconds>(m_opt.timeout, options.timeout);

    options.dropped = [&](const std::string& reason)
    {
        why = reason;
        loop.stop();
    };

    options.delivered = [&]
    {
        why.clear();
        loop.stop();
    };

    Webhook hook(loop, http, std::move(options));
    io::Timer look(loop); // whether the server ends

    const auto check = [&]
    {
        if (stopping())
        {
            loop.stop();
        }
        else
        {
            look.start(std::chrono::milliseconds(200));
        }
    };

    look.setCallback(check);
    check();
    hook.post(j.body);
    loop.run();
    return why;
}
