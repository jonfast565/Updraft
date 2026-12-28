// +--------------------------------------------------------------------------------------------------+
// | File:        ClientImpl.h                                                                        |
// | Description: The connection without its stream's type: a thread, its loop, and what is waiting   |
// |              to be sent.                                                                         |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/ws_client/Client.h"

#include <boost/asio.hpp>
#include <boost/asio/ssl.hpp>
#include <boost/beast.hpp>
#include <boost/beast/ssl.hpp>
#include <boost/beast/websocket.hpp>
#include <boost/beast/websocket/ssl.hpp>
#include <atomic>
#include <deque>
#include <iterator>
#include <mutex>
#include <thread>

namespace updraft::ws
{

namespace asio = boost::asio;

// The connection without its stream's type: a thread, its loop, and what is waiting to be sent.
class Client::Impl
{
public:
    virtual ~Impl() = default;

    void open(Events events)
    {
        m_events = std::move(events);

        const auto work = [this]
        {
            connect();
            m_io.run();
        };

        m_thread = std::thread(work);
    }

    // Messages leave in the order of the calls, whatever their threads: a sealed record is only good right after the
    // one before it. asio's own queue does not promise that, as what its thread posts waits apart from what others
    // post.
    void send(std::string message)
    {
        {
            const std::lock_guard lock(m_lock);

            m_queued += message.size();
            m_new.push_back(std::move(message));
        }

        const auto body = [this]
        {
            takeNew();
        };

        asio::post(m_io, body);
    }

    std::size_t queued() const { return m_queued; }

    int status() const { return m_status; }

    virtual std::string answered(const std::string&) const { return {}; }

    void drop()
    {
        m_silent = true;
        m_io.stop();

        if (m_thread.joinable() && m_thread.get_id() != std::this_thread::get_id())
        {
            m_thread.join();
        }
    }

    void close()
    {
        m_silent = true;

        const auto body = [this]
        {
            m_closing = true;
            m_limit.expires_after(std::chrono::seconds(1)); // for what is queued and the goodbye

            const auto stopOnTimeout = [this](boost::system::error_code e)
            {
                if (!e)
                {
                    m_io.stop();
                }
            };

            m_limit.async_wait(stopOnTimeout);
            takeNew();

            if (m_out.empty() || m_over)
            {
                sayGoodbye();
            }
        };

        asio::post(m_io, body);

        if (m_thread.joinable() && m_thread.get_id() != std::this_thread::get_id())
        {
            m_thread.join();
        }
    }

protected:
    virtual void connect() = 0;
    virtual void write() = 0;
    virtual void sayGoodbye() = 0;

    void opened()
    {
        m_open = true;

        if (m_events.opened && !m_silent)
        {
            m_events.opened();
        }

        if (!m_out.empty())
        {
            write();
        }
        else if (m_closing)
        {
            sayGoodbye();
        }
    }

    void received(std::string m)
    {
        if (m_events.received && !m_silent)
        {
            m_events.received(std::move(m));
        }
    }

    void wrote()
    {
        m_queued -= m_out.front().size();
        m_out.pop_front();

        if (!m_out.empty())
        {
            write();
        }
        else if (m_closing)
        {
            sayGoodbye();
        }
    }

    void over(const std::string& reason)
    {
        if (std::exchange(m_over, true))
        {
            return;
        }

        m_open = false;

        if (m_closing)
        {
            m_io.stop();
        }

        if (m_events.closed && !m_silent)
        {
            m_events.closed(reason);
        }
    }

    asio::io_context m_io{ 1 };
    asio::steady_timer m_limit{ m_io };
    std::deque<std::string> m_out;
    std::atomic<int> m_status{ 0 };
    bool m_open = false;
    bool m_closing = false;
    bool m_over = false;

private:
    void takeNew()
    {
        const bool idle = m_out.empty();

        {
            const std::lock_guard lock(m_lock);

            if (m_over)
            {
                return m_new.clear();
            }

            std::move(m_new.begin(), m_new.end(), std::back_inserter(m_out));
            m_new.clear();
        }

        if (idle && !m_out.empty())
        {
            write();
        }
    }

    Events m_events;
    std::mutex m_lock;
    std::deque<std::string> m_new; // sent and not yet seen by the loop
    std::atomic<std::size_t> m_queued{ 0 };
    std::atomic<bool> m_silent{ false };
    std::thread m_thread;
};

} // namespace updraft::ws
