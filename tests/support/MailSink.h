// +--------------------------------------------------------------------------------------------------+
// | File:        MailSink.h                                                                          |
// | Description: A mail server on this computer that keeps what it is sent.                          |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
// A mail server for the suites: it takes one connection after the other on this computer and keeps what it was sent. It
// offers no encryption and no sign-in unless told to pretend, so that a client that insists on either can be seen to
// stop.
#include "Net.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/Text.h"

#include <doctest/doctest.h>

#include <atomic>
#include <chrono>
#include <cmath>
#include <mutex>
#include <thread>
#include <vector>

namespace updraft::test
{

class MailSink
{
public:
    struct Mail
    {
        std::string from;
        std::string data;
        std::vector<std::string> to;

        // What a person reads: the one text part, decoded. "?" when it isn't there.
        std::string text() const
        {
            const std::string mark = "Content-Transfer-Encoding: base64\n\n";
            const auto at = data.find(mark);

            if (at == std::string::npos)
            {
                return "?";
            }

            const auto from64 = at + mark.size();

            return base::Crypto::fromBase64Up(
                       base::Text::replaceAll(data.substr(from64, data.find("\n--", from64) - from64), "\n", ""),
                       1 << 20)
                .value_or("?");
        }

        std::string subject() const
        {
            const auto at = data.find("Subject: ");

            return at == std::string::npos ? "" : data.substr(at + 9, data.find('\n', at) - at - 9);
        }
    };
    enum class Mood
    {
        Takes,
        RefusesReceivers,
        Silent
    };

    MailSink()
    {
        Net::startup();
        m_fd = ::socket(AF_INET, SOCK_STREAM, 0);

        sockaddr_in address{};
        address.sin_family = AF_INET;
        address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        socklen_t n = sizeof address;

        REQUIRE(::bind(m_fd, reinterpret_cast<sockaddr*>(&address), sizeof address) == 0);
        REQUIRE(::listen(m_fd, 8) == 0);
        REQUIRE(::getsockname(m_fd, reinterpret_cast<sockaddr*>(&address), &n) == 0);
        m_port = ntohs(address.sin_port);
        Net::nonBlocking(m_fd);

        const auto work = [this]
        {
            run();
        };

        m_thread = std::thread(work);
    }

    ~MailSink()
    {
        m_stop = true;
        m_thread.join();
        Net::close(m_fd);
    }

    int port() const { return m_port; }

    void set(Mood m) { m_mood = m; }

    std::vector<Mail> mails() const
    {
        const std::lock_guard guard(m_lock);

        return m_mails;
    }

    std::string talk() const
    {
        const std::lock_guard guard(m_lock);

        return m_talk;
    } // every line a client said

private:
    static bool startsWith(const std::string& line, const char* what) { return line.rfind(what, 0) == 0; }

    void run()
    {
        while (!m_stop)
        {
            if (!Net::poll(m_fd, POLLIN, 50))
            {
                continue;
            }

            const Net::Fd accepted = ::accept(m_fd, nullptr, nullptr);

            if (accepted == Net::invalid)
            {
                continue;
            }

            Net::nonBlocking(accepted);
            serve(accepted);
            Net::close(accepted);
        }
    }

    bool line(Net::Fd c, std::string* out)
    {
        while (!m_stop)
        {
            if (const auto end = m_in.find("\r\n"); end != std::string::npos)
            {
                *out = m_in.substr(0, end);

                m_in.erase(0, end + 2);
                return true;
            }

            if (!Net::poll(c, POLLIN, 50))
            {
                continue;
            }

            char part[4096];
            const long n = Net::recv(c, part, sizeof part);

            if (n == 0 || (n < 0 && !Net::wouldBlock()))
            {
                return false;
            }

            if (n > 0)
            {
                m_in.append(part, std::size_t(n));
            }
        }

        return false;
    }

    void say(Net::Fd c, const std::string& text) { (void)Net::send(c, (text + "\r\n").c_str(), text.size() + 2); }

    void serve(Net::Fd c)
    {
        m_in.clear();

        if (m_mood == Mood::Silent)
        {
            while (!m_stop && m_mood == Mood::Silent)
            {
                std::this_thread::sleep_for(std::chrono::milliseconds(20));
            }

            return;
        }

        Mail mail;

        say(c, "220 sink");

        for (std::string l; line(c, &l);)
        {
            {
                const std::lock_guard guard(m_lock);

                m_talk += l + "\n";
            }

            if (startsWith(l, "EHLO") || startsWith(l, "HELO"))
            {
                say(c, "250 sink");
            }
            else if (startsWith(l, "MAIL FROM:"))
            {
                mail =
                {
                    l.substr(10),
                    {},
                    {}
                };

                say(c, "250 ok");
            }
            else if (startsWith(l, "RCPT TO:"))
            {
                mail.to.push_back(l.substr(8));
                say(c, m_mood == Mood::RefusesReceivers ? "550 nobody here" : "250 ok");
            }
            else if (l == "DATA")
            {
                say(c, "354 go on");

                for (std::string d; line(c, &d) && d != ".";)
                {
                    mail.data += d + "\n";
                }

                {
                    const std::lock_guard guard(m_lock);

                    m_mails.push_back(mail);
                }

                say(c, "250 taken");
            }
            else if (l == "QUIT")
            {
                say(c, "221 bye");
                return;
            }
            else
            {
                say(c, "502 no");
            }
        }
    }

    Net::Fd m_fd = Net::invalid;
    int m_port = 0;
    std::atomic<bool> m_stop{ false };
    std::atomic<Mood> m_mood{ Mood::Takes };
    std::string m_in; // its thread's
    mutable std::mutex m_lock;
    std::vector<Mail> m_mails;
    std::string m_talk;
    std::thread m_thread;
};

} // namespace updraft::test
