#include "CallbackListener.h"

#include "updraft/base/Secret.h"

namespace updraft::fleet_client
{

bool CallbackListener::start(const std::vector<int>& ports, std::string* why)
{
    for (const int port : ports.empty() ? std::vector<int>{ 0 } : ports)
    {
        http::HttpServer::Options o;
        o.bindAddress = "127.0.0.1";
        o.port = std::uint16_t(port);
        o.maxRequest = 16 * 1024;
        m_server = std::make_unique<http::HttpServer>(o,
                                                      [this](const http::ResponderPtr& s, const http::Request& r)
                                                      {
                                                          serve(s, r);
                                                      });

        if (m_server->start(why))
        {
            return true;
        }
    }

    m_server.reset();
    return false;
}

std::string CallbackListener::redirectUri() const
{
    return "http://127.0.0.1:" + std::to_string(m_server->port()) + m_path;
}

void CallbackListener::expect(const std::string& state)
{
    std::lock_guard g(m_lock);
    m_state = state;
}

// Fixed text only: nothing the request carried is shown back.
void CallbackListener::page(const http::ResponderPtr& s, int status, const char* text)
{
    const std::string body =
        std::string(
            "<!doctype html><meta charset=utf-8><title>Updraft Fleet</title><body style=\"font:16px system-ui;margin:4em;text-align:center\"><p>") +
        text + "</p>";
    s->send(status, body,
            {
                { "Content-Type", "text/html; charset=utf-8" },
                { "Cache-Control", "no-store" },
                { "Referrer-Policy", "no-referrer" },
                { "Content-Security-Policy", "default-src 'none'; style-src 'unsafe-inline'" },
                { "X-Content-Type-Options", "nosniff" }
            });
}

void CallbackListener::serve(const http::ResponderPtr& s, const http::Request& r)
{
    Answer a;

    {
        std::lock_guard g(m_lock);

        const bool ours = r.method == "GET" && r.path == m_path && !m_state.empty() &&
                          base::Secret::equal(r.query.value("state"), m_state);
        if (!ours)
        {
            return page(s, 404, "Nothing is waiting for this.");
        }

        m_state.clear(); // one answer
    }

    a.code = r.query.value("code");
    a.refused = a.code.empty();
    page(s, 200,
         a.refused ? "The sign-in was not completed. You can close this window and return to Updraft."
                   : "You can close this window and return to Updraft.");
    m_answered(std::move(a));
}

} // namespace updraft::fleet_client
