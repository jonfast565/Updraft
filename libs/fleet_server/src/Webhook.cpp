#include "Webhook.h"

#include "updraft/base/Crypto.h"
#include "updraft/fleet/AlertSettings.h"

#include <algorithm>

using namespace updraft;

Webhook::Webhook(io::Scheduler& scheduler, io::HttpClient& http, Options o)
    : m_scheduler(scheduler),
      m_http(http),
      m_opt(std::move(o)),
      m_pause(scheduler),
      m_deadline(scheduler),
      m_nextPause(m_opt.firstPause)
{
    const auto callback = [this]
    {
        sendNext();
    };

    m_pause.setCallback(callback);

    const auto onTimeout = [this]
    {
        if (m_call)
        {
            m_call->abort(); // silent: no handler runs after it
        }

        ended(m_sending, 0, true);
    };

    m_deadline.setCallback(onTimeout);
}

Webhook::~Webhook()
{
    if (m_call)
    {
        m_call->abort();
    }
}

std::string Webhook::problem(const std::string& url, const std::string& secret)
{
    if (std::string why = fleet::AlertSettings::webhookProblem(url); !why.empty())
    {
        return why;
    }

    if (secret.empty())
    {
        return "a webhook needs a secret to sign with (--webhook-secret-file, or UPDRAFT_WEBHOOK_SECRET)";
    }

    if (secret.size() < kMinSecret)
    {
        return "the webhook secret must be at least " + std::to_string(kMinSecret) + " bytes";
    }

    return {};
}

std::string Webhook::signature(const std::string& body, const std::string& secret)
{
    return "sha256=" + base::Crypto::toHex(base::Crypto::hmacSha256(body, secret));
}

void Webhook::post(std::string body)
{
    if (m_queue.size() >= m_opt.queue)
    {
        const std::size_t oldest = m_busy ? 1 : 0; // the one on its way may still arrive

        if (m_queue.size() <= oldest)
        {
            drop("the queue is full");
            return;
        }

        m_queue.erase(m_queue.begin() + std::ptrdiff_t(oldest));

        if (oldest == 0)
        {
            m_tries = 0;
        }

        drop("the queue is full");
    }

    m_queue.push_back(std::move(body));
    sendNext();
}

void Webhook::sendNext()
{
    if (m_busy || m_pause.isActive() || m_queue.empty())
    {
        return;
    }

    m_busy = true;
    ++m_sending;

    io::HttpRequest request;
    request.method = "POST";
    request.url = m_opt.url;
    request.body = m_queue.front();
    request.timeoutMs = int(m_opt.timeout.count());

    request.setHeader("Content-Type", "application/json");
    request.setHeader("User-Agent", "updraftfleetd");
    request.setHeader("X-Updraft-Signature", signature(request.body, m_opt.secret));

    auto status = std::make_shared<int>(0);
    io::HttpClient::Handlers handlers;

    handlers.onResponse = [status](const io::HttpResponse& resp)
    {
        *status = resp.status;

        return true;
    }; // a redirect is not followed by any backend

    handlers.onData = [](std::string_view)
    {
        return true;
    }; // what it says does not matter

    handlers.onDone =
        [this, sending = m_sending, status, alive = std::weak_ptr<bool>(m_alive)](const base::Error* error)
    {
        // out of the call's own handler before the next one starts
        auto body = [this, alive, sending, status = *status, failed = error != nullptr]
        {
            if (!alive.expired())
            {
                ended(sending, status, failed);
            }
        };

        m_scheduler.post(std::move(body));
    };

    m_deadline.start(m_opt.timeout);
    m_call = m_http.send(std::move(request), std::move(handlers));
}

Webhook::Verdict Webhook::judge(int status, bool networkError)
{
    if (status >= 200 && status < 300)
    {
        return Verdict::Delivered; // it said yes, even if the rest was cut short
    }

    if (status == 0 || status == 408 || status == 429 || status >= 500)
    {
        return Verdict::Again;
    }

    return networkError && status < 300 ? Verdict::Again : Verdict::Drop;
}

void Webhook::ended(std::uint64_t sending, int status, bool networkError)
{
    if (!m_busy || sending != m_sending)
    {
        return; // the deadline and the answer crossed
    }

    m_busy = false;
    m_call.reset();
    m_deadline.stop();

    const Verdict verdict = judge(status, networkError);
    const std::string what =
        status == 0 ? "the receiver did not answer" : "the receiver answered HTTP " + std::to_string(status);

    if (verdict == Verdict::Again && ++m_tries < m_opt.attempts)
    {
        m_pause.start(m_nextPause);
        m_nextPause = std::min(m_nextPause * 2, m_opt.longestPause);
        return;
    }

    m_queue.pop_front();
    m_tries = 0;

    if (verdict == Verdict::Delivered)
    {
        m_nextPause = m_opt.firstPause;

        if (m_opt.delivered)
        {
            m_opt.delivered();
        }
    }
    else
    {
        drop(status >= 300 && status < 400 ? what + " (redirects are not followed)" : what);
    }

    sendNext();
}

void Webhook::drop(const std::string& reason)
{
    if (m_opt.dropped)
    {
        m_opt.dropped(reason);
    }
}
