// +--------------------------------------------------------------------------------------------------+
// | File:        Connection.h                                                                        |
// | Description: One request and its answer, or a stream or a WebSocket in place of the answer.      |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "Answering.h"
#include "Gate.h"
#include "Handle.h"
#include "Peerless.h"
#include "Shared.h"
#include "updraft/httpserver/HttpServer.h"
#include "updraft/httpserver/Intake.h"

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <netdb.h>
#include <sys/socket.h>
#endif
#include <boost/asio.hpp>
#include <boost/asio/ssl.hpp>
#include <boost/beast.hpp>
#include <boost/beast/ssl.hpp>
#include <boost/beast/websocket.hpp>
#include <boost/beast/websocket/ssl.hpp>
#include <array>
#include <algorithm>
#include <deque>
#include <iterator>
#include <mutex>
#include <set>
#include <type_traits>

namespace updraft::http
{

namespace asio = boost::asio;
namespace beast = boost::beast;
namespace websocket = beast::websocket;
using namespace std::chrono_literals;

// One request and its answer, or a stream or a WebSocket in place of the answer. A client that wants it may ask again
// after the answer, and so on.
template <class S>
class Connection final : public Peerless, public std::enable_shared_from_this<Connection<S>>
{
    using tcp = asio::ip::tcp;
    using Body = Responder::Connection::Body;
    using Everyone = std::set<std::shared_ptr<Peerless>>;

public:
    template <class... A>
    explicit Connection(Everyone& all, A&&... a)
        : m_all(all),
          m_stream(std::forward<A>(a)...),
          m_timer(m_stream.get_executor())
    {}

    // `seat`: held until the request is there.
    void start(const HttpServer::Options& o, const HttpServer::Handler& h, const std::shared_ptr<Gate>& gate, Peer peer,
               std::shared_ptr<void> seat)
    {
        m_seat = std::move(seat);
        m_stalled = o.stalled;
        m_unused = o.unused;
        m_mostAhead = o.maxRequest;

        m_handler = [this, h](const ResponderPtr& r, const Request& q)
        {
            m_upgrade = Responder::isUpgrade(q);
            m_shared->stays = q.staysOpen && !m_upgrade && m_unused > 0s;
            h(r, q);
        };

        // Each request has a responder of its own: whoever keeps one can't answer the next with it.
        m_expect = [this, &o, gate, peer = std::move(peer)]
        {
            m_shared = std::make_shared<Shared>();

            const Handle handle(gate, this->weak_from_this(), m_shared);

            m_intake = std::make_unique<Intake>(
                o, m_handler, std::make_shared<Responder>(std::make_shared<Answering>(handle, m_shared)), peer);
        };

        m_expect();
        limit(30s); // for the whole request

        if constexpr (kTls)
        {
            const auto seen = [this](boost::system::error_code e, auto...)
            {
                return e ? drop() : read();
            };

            m_stream.async_handshake(asio::ssl::stream_base::server, then(seen));
        }
        else
        {
            read();
        }
    }

    void answer(std::string head, Body body) override
    {
        if (m_gone)
        {
            return;
        }

        m_answered = true;
        m_body = std::move(body);
        m_rest = m_body.length;
        m_piece = std::move(head);
        writePiece();
    }

    void beginStream(std::string head) override
    {
        if (m_gone)
        {
            return;
        }

        m_streaming = true;
        m_out.push_front(std::make_shared<const std::string>(std::move(head)));
        m_shared->queued += m_out.front()->size();
        takeFresh();
        writeNext();
    }

    void beginSocket(const Request& r, WebSocket::Options o, WebSocket::Events e) override
    {
        m_events = std::move(e);

        if (m_gone)
        {
            return over();
        }

        m_ws.emplace(std::move(m_stream));
        m_ws->set_option(websocket::stream_base::timeout{ 10s, o.idle, true });

        if (!o.headers.empty())
        {
            auto addHeaders = [more = o.headers](websocket::response_type& a)
            {
                for (const auto& [k, v] : more)
                {
                    a.set(k, v);
                }
            };

            m_ws->set_option(websocket::stream_base::decorator(std::move(addHeaders)));
        }

        m_ws->read_message_max(o.maxMessage);
        m_ws->write_buffer_bytes(64 * 1024);
        m_ws->binary(o.binary);
        m_ws->auto_fragment(false);
        m_ask.method(beast::http::verb::get);
        m_ask.target("/");
        m_ask.version(11);

        for (const auto& [k, v] : r.headers)
        {
            m_ask.set(k, v);
        }

        const auto seen = [this](boost::system::error_code failed, auto...)
        {
            if (failed || m_gone)
            {
                return drop();
            }

            m_wsOpen = true;

            if (m_events.opened)
            {
                m_events.opened();
            }

            receive();
            takeFresh();
            writeNext();

            if (m_finishing && m_out.empty())
            {
                sayGoodbye();
            }
        };

        m_ws->async_accept(m_ask, then(seen));
    }

    void takeFresh() override
    {
        {
            const std::lock_guard guard(m_shared->lock);

            std::move(m_shared->fresh.begin(), m_shared->fresh.end(), std::back_inserter(m_out));
            m_shared->fresh.clear();
        }

        writeNext();
    }

    void resume() override
    {
        if (m_held.empty() || m_gone)
        {
            return;
        }

        offer();

        if (m_left && m_held.empty())
        {
            return drop();
        }

        receive();
    }

    void finish(const std::string& why) override
    {
        if (m_gone || m_finishing)
        {
            return;
        }

        m_finishing = true;
        m_why = why;
        limit(5s); // for a client that takes nothing any more
        takeFresh();

        if (!m_out.empty() || m_writing)
        {
            return;
        }

        if (m_wsOpen)
        {
            sayGoodbye();
        }
        else if (m_streaming)
        {
            goodEnd();
        }
    }

    void drop() override
    {
        if (std::exchange(m_gone, true))
        {
            return;
        }

        const auto keep = this->shared_from_this();

        m_shared->open = false;
        m_timer.cancel();

        boost::system::error_code ignored;
        tcp::socket& s = m_ws ? beast::get_lowest_layer(*m_ws).socket() : beast::get_lowest_layer(m_stream).socket();

        s.close(ignored);
        m_seat.reset();
        m_intake.reset(); // its responder points back here
        m_all.erase(keep);
        over();
    }

private:
    static constexpr bool kTls = !std::is_same_v<S, beast::tcp_stream>;
    static constexpr std::uint64_t kPiece = 256 * 1024;
    // held back; an empty message costs something too
    static constexpr std::size_t kAhead = 256 * 1024;
    static constexpr std::size_t kPerMessage = 64;

    // A completion handler that keeps this connection alive.
    template <class F>
    auto then(F f)
    {
        return [self = this->shared_from_this(), f = std::move(f)](auto&&... a) mutable
        {
            f(std::forward<decltype(a)>(a)...);
        };
    }

    void limit(std::chrono::seconds time)
    {
        m_timer.expires_after(time);

        auto dropOnTimeout = [weak = this->weak_from_this()](boost::system::error_code e)
        {
            if (const auto self = weak.lock(); self && !e)
            {
                self->drop();
            }
        };

        m_timer.async_wait(std::move(dropOnTimeout));
    }

    // The request; after it only whether the client is still there. Not once it asks for a WebSocket, which reads for
    // itself.
    void read()
    {
        if (m_reading || m_gone)
        {
            return;
        }

        m_reading = true;

        const auto seen = [this](boost::system::error_code e, std::size_t n)
        {
            m_reading = false;

            if (m_gone)
            {
                return; // it was read just before drop(), which closes the socket but cannot take this back
            }

            if (m_ending && !m_hungUp)
            {
                return goodEnd();
            }

            if (e)
            {
                return drop();
            }

            if (m_hungUp)
            {
                return drain();
            }

            take(std::string_view(m_in.data(), n));

            if (m_gone)
            {
                return;
            }

            if (!m_upgrade)
            {
                read();
            }
        };

        m_stream.async_read_some(asio::buffer(m_in), then(seen));
    }

    void take(std::string_view bytes)
    {
        if (!m_intake->done())
        {
            m_intake->feed(bytes.data(), bytes.size());
        }
        else if (m_shared->stays)
        {
            // it has the answer already, and asks again before this side knows that
            m_ahead += bytes;

            if (m_ahead.size() > m_mostAhead)
            {
                return drop();
            }
        }

        if (!m_intake->done())
        {
            return;
        }

        m_seat.reset();

        if (!m_answered && !m_finishing)
        {
            m_timer.cancel();
        }
    }

    // The answer is out, and the connection stays for the next request.
    void again()
    {
        m_answered = false;
        m_expect();
        limit(m_unused);

        if (const std::string ahead = std::exchange(m_ahead, {}); !ahead.empty())
        {
            take(ahead);
        }
    }

    void writePiece()
    {
        limit(m_stalled);

        // each part that goes out buys more time: a slow client is served, one that takes nothing is not
        const auto onward = [this](boost::system::error_code e, std::size_t n)
        {
            if (!e && n > 0)
            {
                limit(m_stalled);
            }

            return asio::transfer_all()(e, n);
        };

        const auto seen = [this](boost::system::error_code e, std::size_t)
        {
            if (e || m_gone)
            {
                return drop();
            }

            if (m_rest == 0)
            {
                return m_shared->stays && !m_finishing ? again() : goodEnd();
            }

            m_piece.resize(std::size_t(std::min(m_rest, kPiece)));

            const long n = m_body.read(m_piece.data(), m_piece.size());

            if (n <= 0)
            {
                return drop();
            }

            m_piece.resize(std::size_t(n));
            m_rest -= std::uint64_t(n);
            writePiece();
        };

        asio::async_write(m_stream, asio::buffer(m_piece), onward, then(seen));
    }

    // Everything is sent. The client closes, or gets two seconds: closing first could take the answer away from it.
    void goodEnd()
    {
        if (m_gone)
        {
            return;
        }

        if (!std::exchange(m_ending, true))
        {
            limit(2s);
        }

        if constexpr (kTls)
        {
            if (m_reading)
            {
                return beast::get_lowest_layer(m_stream).cancel(); // read() comes back here
            }

            const auto seen = [this](auto...)
            {
                hangUp();
            };

            m_stream.async_shutdown(then(seen));
        }
        else
        {
            hangUp();
        }
    }

    void hangUp()
    {
        if (m_gone || std::exchange(m_hungUp, true))
        {
            return;
        }

        boost::system::error_code ignored;

        beast::get_lowest_layer(m_stream).socket().shutdown(tcp::socket::shutdown_send, ignored);

        if (!m_reading)
        {
            drain();
        }
    }

    void drain()
    {
        const auto seen = [this](boost::system::error_code e, std::size_t)
        {
            return e ? drop() : drain();
        };

        beast::get_lowest_layer(m_stream).async_read_some(asio::buffer(m_in), then(seen));
    }

    void writeNext()
    {
        if (m_writing || m_gone || m_out.empty() || !(m_streaming || m_wsOpen))
        {
            return;
        }

        m_writing = true;

        const auto seen = [this](boost::system::error_code e, std::size_t)
        {
            wrote(e);
        };

        auto done = then(seen);
        if (m_ws)
        {
            m_ws->async_write(asio::buffer(*m_out.front()), std::move(done));
        }
        else
        {
            asio::async_write(m_stream, asio::buffer(*m_out.front()), std::move(done));
        }
    }

    void wrote(boost::system::error_code e)
    {
        m_writing = false;

        if (e || m_gone)
        {
            return drop();
        }

        m_shared->queued -= m_out.front()->size();
        m_out.pop_front();

        if (m_events.sent)
        {
            m_events.sent(m_shared->queued);
        }

        writeNext();

        if (!m_finishing || !m_out.empty() || m_writing)
        {
            return;
        }

        if (m_ws)
        {
            sayGoodbye();
        }
        else
        {
            goodEnd();
        }
    }

    // It reads a little ahead of what is wanted: only a read tells that the client is gone or answers pings.
    void receive()
    {
        if (m_gone || m_finishing || m_left || m_receiving || m_heldBytes >= kAhead)
        {
            return;
        }

        m_receiving = true;

        const auto seen = [this](boost::system::error_code e, std::size_t)
        {
            m_receiving = false;

            if (m_gone)
            {
                return;
            }

            if (e)
            {
                return clientLeft();
            }

            m_held.push_back(std::make_shared<const std::string>(beast::buffers_to_string(m_buffer.data())));
            m_heldBytes += m_held.back()->size() + kPerMessage;
            m_buffer.consume(m_buffer.size());
            offer();
            receive();
        };

        m_ws->async_read(m_buffer, then(seen));
    }

    // In order, until one is not wanted: resume() offers it again.
    void offer()
    {
        while (!m_held.empty())
        {
            const WebSocket::Message message = m_held.front();

            if (m_events.message && !m_events.message(message))
            {
                return;
            }

            m_heldBytes -= message->size() + kPerMessage;
            m_held.pop_front();
        }
    }

    // What it said last may still be wanted, but not for ever.
    void clientLeft()
    {
        if (m_held.empty() || m_finishing)
        {
            return drop();
        }

        m_left = true;
        limit(5s);
    }

    void sayGoodbye()
    {
        if (!std::exchange(m_wsOpen, false))
        {
            return;
        }

        const auto seen = [this](boost::system::error_code)
        {
            drop();
        };

        m_ws->async_close({ websocket::close_code::normal, m_why }, then(seen));
    }

    void over()
    {
        const auto before = std::exchange(m_events, {}); // what it holds may hold this
        if (before.closed)
        {
            before.closed();
        }
    }

    Everyone& m_all;
    S m_stream;
    std::shared_ptr<void> m_seat;
    std::chrono::seconds m_stalled{ 60 };
    std::chrono::seconds m_unused{ 0 };
    std::size_t m_mostAhead = 0;
    std::string m_ahead; // of the next request
    asio::steady_timer m_timer;
    std::shared_ptr<Shared> m_shared = std::make_shared<Shared>();
    HttpServer::Handler m_handler;
    std::function<void()> m_expect; // the next request
    std::unique_ptr<Intake> m_intake;
    std::array<char, 16 * 1024> m_in;
    std::string m_piece;
    Body m_body; // a long answer's rest, read as the client takes it
    std::uint64_t m_rest = 0;
    std::optional<websocket::stream<S>> m_ws;
    websocket::request_type m_ask;
    WebSocket::Events m_events;
    beast::flat_buffer m_buffer;
    std::deque<WebSocket::Message> m_held; // read, and not wanted yet
    std::size_t m_heldBytes = 0;
    std::deque<WebSocket::Message> m_out;
    std::string m_why;
    bool m_reading = false;
    bool m_upgrade = false;
    bool m_answered = false;
    bool m_streaming = false;
    bool m_wsOpen = false;
    bool m_writing = false;
    bool m_receiving = false;
    bool m_left = false;
    bool m_finishing = false;
    bool m_ending = false;
    bool m_hungUp = false;
    bool m_gone = false;
};

} // namespace updraft::http
