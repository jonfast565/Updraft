// +--------------------------------------------------------------------------------------------------+
// | File:        BadProxy.h                                                                          |
// | Description: A proxy between client and server that passes bytes on and spoils them as it is     |
// |              told.                                                                               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
// A stand-in for what sits between a client and a server: passes bytes on, and spoils them as it is told.
#include "Net.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <mutex>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

namespace updraft::test
{

class BadProxy
{
public:
    enum class Mode
    {
        Pass,
        RefuseUpgrades,  // 403 to a WebSocket
        SwallowUpgrades, // accepts a WebSocket and then lets nothing back
        HoldEvents,      // the same, and keeps the answer of an event stream until it ends
        LoseAnswers,     // every third plain request arrives and its answer does not
        CutStreams,      // an event stream breaks off after half a megabyte
        Dead             // answers nobody
    };
    std::atomic<Mode> mode{ Mode::Pass };
    std::atomic<int> upgrades{ 0 };
    std::atomic<int> streams{ 0 };
    std::atomic<int> plain{ 0 };
    std::atomic<int> lost{ 0 };

    explicit BadProxy(std::uint16_t to)
        : m_to(to)
    {
        Net::startup();
        m_listen = ::socket(AF_INET, SOCK_STREAM, 0);

        sockaddr_in address{};
        address.sin_family = AF_INET;
        address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        socklen_t n = sizeof address;

        REQUIRE(::bind(m_listen, reinterpret_cast<sockaddr*>(&address), sizeof address) == 0);
        REQUIRE(::listen(m_listen, 64) == 0);
        REQUIRE(::getsockname(m_listen, reinterpret_cast<sockaddr*>(&address), &n) == 0);
        m_port = ntohs(address.sin_port);

        const auto work = [this]
        {
            accept();
        };

        m_accept = std::thread(work);
    }

    ~BadProxy()
    {
        m_stop = true;
        m_accept.join();

        for (auto& t : m_connections)
        {
            t.join();
        }

        Net::close(m_listen);
    }

    std::uint16_t port() const { return m_port; }

private:
    enum class Kind
    {
        Socket,
        Events,
        Plain
    };

    void accept()
    {
        while (!m_stop)
        {
            if (Net::poll(m_listen, POLLIN, 50) == 0)
            {
                continue;
            }

            const Net::Fd accepted = ::accept(m_listen, nullptr, nullptr);

            if (accepted == Net::invalid)
            {
                continue;
            }

            Net::nonBlocking(accepted);

            auto serveClient = [this, accepted]
            {
                serve(accepted);
                Net::close(accepted);
            };

            m_connections.emplace_back(std::move(serveClient));
        }
    }

    static bool all(Net::Fd to, std::string_view data)
    {
        while (!data.empty())
        {
            const long n = Net::send(to, data.data(), data.size());
            if (n > 0)
            {
                data.remove_prefix(std::size_t(n));
            }
            else if (n < 0 && Net::wouldBlock())
            {
                Net::poll(to, POLLOUT, 100);
            }
            else
            {
                return false;
            }
        }

        return true;
    }

    // What has come: appended to `out`; false at the end of the connection.
    static bool some(Net::Fd from, std::string* out)
    {
        char buf[32768];
        const long n = Net::recv(from, buf, sizeof buf);

        if (n > 0)
        {
            out->append(buf, std::size_t(n));
        }

        return n > 0 || (n < 0 && Net::wouldBlock());
    }

    void serve(Net::Fd client)
    {
        const Mode otherMode = mode;
        std::string head;

        while (!m_stop && head.find("\r\n\r\n") == std::string::npos)
        {
            if (Net::poll(client, POLLIN, 50) != 0 && !some(client, &head))
            {
                return;
            }
        }

        const Kind kind = head.find("Upgrade: websocket") != std::string::npos  ? Kind::Socket
                          : head.find("text/event-stream") != std::string::npos ? Kind::Events
                                                                                : Kind::Plain;
        const int nth = ++(kind == Kind::Socket ? upgrades : kind == Kind::Events ? streams : plain);

        if (otherMode == Mode::Dead)
        {
            return;
        }

        if (otherMode == Mode::RefuseUpgrades && kind == Kind::Socket)
        {
            all(client, "HTTP/1.1 403 Forbidden\r\nContent-Length: 0\r\nConnection: close\r\n\r\n");
            return;
        }

        std::string error;
        const Net::Fd server = Net::connect("127.0.0.1", m_to, &error);

        if (server == Net::invalid)
        {
            return;
        }

        const bool lose = otherMode == Mode::LoseAnswers && kind == Kind::Plain && nth % 3 == 0;

        lost += lose;

        if (all(server, head))
        {
            between(client, server, otherMode, kind, lose);
        }

        Net::close(server);
    }

    void between(Net::Fd client, Net::Fd server, Mode m, Kind kind, bool lose)
    {
        std::size_t passed = 0;
        bool answered = false;
        for (std::string up, down; !m_stop; up.clear(), down.clear())
        {
            if (mode == Mode::Dead || (m == Mode::CutStreams && kind == Kind::Events && passed > 500 * 1024))
            {
                return;
            }

            if (Net::poll(client, POLLIN, 2) != 0 && !some(client, &up))
            {
                return;
            }

            if (!all(server, up))
            {
                return;
            }

            if (Net::poll(server, POLLIN, 2) != 0 && !some(server, &down))
            {
                return;
            }

            const bool swallow =
                kind == Kind::Socket && (m == Mode::SwallowUpgrades || m == Mode::HoldEvents) && answered;
            if (lose || swallow || (kind == Kind::Events && m == Mode::HoldEvents))
            {
                continue;
            }

            if (kind == Kind::Socket && !down.empty() && !answered && m != Mode::Pass && m != Mode::RefuseUpgrades &&
                m != Mode::LoseAnswers && m != Mode::CutStreams)
            {
                down.resize(std::min(down.size(), down.find("\r\n\r\n") + 4)); // the acceptance alone
            }

            answered = answered || !down.empty();
            passed += down.size();

            if (!all(client, down))
            {
                return;
            }
        }
    }

    std::uint16_t m_to;
    std::uint16_t m_port = 0;
    Net::Fd m_listen = Net::invalid;
    std::atomic<bool> m_stop{ false };
    std::thread m_accept;
    std::vector<std::thread> m_connections;
};

} // namespace updraft::test
