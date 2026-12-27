#include "Peer.h"

#include "support/ListOps.h"
#include "support/MapOps.h"
#include "support/TestHttpServer.h"

#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>

using namespace updraft;

void Peer::answer(const Conn& c, const updraft::test::TestHttpServer::Request& q)
{
    m_asked.push_back(q);
    const auto send = [&](int status, const std::string& headers, std::size_t length, std::string_view body, bool close)
    {
        c->write(updraft::test::TestHttpServer::statusLine(status) + headers +
                 "Content-Length: " + std::to_string(length) + "\r\nConnection: close\r\n\r\n" + std::string(body));

        if (close)
        {
            c->close();
        }
    };

    switch (m_mode)
    {
    case Mode::Missing:
        return send(404, "", 0, "", true);
    case Mode::WrongBytes:
        return send(200, "", m_bytes.size(), std::string(m_bytes.size(), 'x'), true);
    case Mode::TooLong:
        return send(200, "", m_bytes.size() + 7, m_bytes + "trailer", true);
    case Mode::Redirect:
        return send(302, "Location: " + m_elsewhere + "/package/x\r\n", 0, "", true);
    case Mode::Silent:
        return send(200, "", m_bytes.size(), m_bytes.substr(0, m_bytes.size() / 2), false); // half, then nothing
    case Mode::Crawl:
        send(200, "", m_bytes.size(), "", false);
        return drip(c, 0);
    case Mode::Good:
        return send(200, "", m_bytes.size(), m_bytes, true);
    }
}

void Peer::drip(const Conn& c, std::size_t at)
{
    if (!c->isOpen() || at >= m_bytes.size())
    {
        return;
    }

    c->write(std::string_view(m_bytes).substr(at, 1));
    c->after(std::chrono::milliseconds(20),
             [this, weak = std::weak_ptr(c), at]
             {
                 if (const auto conn = weak.lock())
                 {
                     drip(conn, at + 1);
                 }
             });
}
