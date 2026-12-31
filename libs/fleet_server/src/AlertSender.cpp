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
    {
        std::lock_guard lock(m_lock);

        m_stop = true;
    }

    m_wake.notify_all();

    if (m_thread.joinable())
    {
        m_thread.join();
    }
}

bool AlertSender::stopping()
{
    std::lock_guard lock(m_lock);

    return m_stop;
}

bool AlertSender::send(Job j)
{
    constexpr std::size_t kMost = 8; // one per receiver, and what admins try out
    std::lock_guard lock(m_lock);

    if (m_stop || m_jobs.size() >= kMost)
    {
        return false;
    }

    m_jobs.push_back(std::move(j));

    if (!m_thread.joinable())
    {
        const auto work = [this]
        {
            run();
        };

        m_thread = std::thread(work);
    }

    m_wake.notify_all();
    return true;
}

void AlertSender::run()
{
    for (;;)
    {
        Job job;

        {
            std::unique_lock lock(m_lock);

            const auto rule = [this]
            {
                return m_stop || !m_jobs.empty();
            };

            m_wake.wait(lock, rule);

            if (m_stop)
            {
                return;
            }

            job = std::move(m_jobs.front());
            m_jobs.pop_front();
        }

        const std::string why = deliver(job);

        if (stopping())
        {
            return;
        }

        job.done(why);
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
        return stopping();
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
