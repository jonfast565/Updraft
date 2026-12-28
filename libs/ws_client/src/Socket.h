// +--------------------------------------------------------------------------------------------------+
// | File:        Socket.h                                                                            |
// | Description: The WebSocket connection itself, over plain TCP or TLS, as the client's             |
// |              implementation.                                                                     |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "ClientImpl.h"
#include "Target.h"
#include "updraft/ws_client/Client.h"

#include <boost/asio.hpp>
#include <boost/asio/ssl.hpp>
#include <boost/beast.hpp>
#include <boost/beast/ssl.hpp>
#include <boost/beast/websocket.hpp>
#include <boost/beast/websocket/ssl.hpp>
#include <type_traits>

namespace updraft::ws
{

namespace asio = boost::asio;
namespace beast = boost::beast;
namespace websocket = beast::websocket;

template <class Stream>
class Socket final : public Client::Impl
{
    using tcp = asio::ip::tcp;

public:
    template <class... A>
    Socket(Client::Options o, Target t, std::unique_ptr<asio::ssl::context> tls, A&&... a)
        : m_opt(std::move(o)),
          m_target(std::move(t)),
          m_tls(std::move(tls)),
          m_resolver(m_io),
          m_ws(m_io, std::forward<A>(a)...)
    {}

    std::string answered(const std::string& header) const override
    {
        const auto one = m_answer[header];

        return { one.data(), one.size() };
    }

private:
    static constexpr bool kTls = !std::is_same_v<Stream, beast::tcp_stream>;

    void connect() override
    {
        const auto onResolved = [this](boost::system::error_code e, const tcp::resolver::results_type& r)
        {
            if (e)
            {
                return over("unreachable");
            }

            beast::get_lowest_layer(m_ws).expires_after(std::chrono::seconds(20));

            const auto onConnected = [this](boost::system::error_code failed, const tcp::endpoint&)
            {
                if (failed)
                {
                    return over("unreachable");
                }

                beast::get_lowest_layer(m_ws).socket().set_option(tcp::no_delay(true), failed);
                secure();
            };

            beast::get_lowest_layer(m_ws).async_connect(r, onConnected);
        };

        m_resolver.async_resolve(m_target.host, m_target.port, onResolved);
    }

    void secure()
    {
        if constexpr (kTls)
        {
            SSL_set_tlsext_host_name(m_ws.next_layer().native_handle(), m_target.host.c_str());

            const auto onHandshake = [this](boost::system::error_code e)
            {
                return e ? over("tls") : upgrade();
            };

            m_ws.next_layer().async_handshake(asio::ssl::stream_base::client, onHandshake);
        }
        else
        {
            upgrade();
        }
    }

    void upgrade()
    {
        beast::get_lowest_layer(m_ws).expires_never(); // the WebSocket has its own timeouts
        m_ws.set_option(websocket::stream_base::timeout{ std::chrono::seconds(15), m_opt.idle, true });

        const auto addHeaders = [this](websocket::request_type& r)
        {
            if (!m_opt.bearer.empty())
            {
                r.set(beast::http::field::authorization, "Bearer " + m_opt.bearer);
            }

            r.set(beast::http::field::user_agent, m_opt.userAgent);

            for (const auto& [name, value] : m_opt.headers)
            {
                r.set(name, value);
            }
        };

        m_ws.set_option(websocket::stream_base::decorator(addHeaders));
        m_ws.read_message_max(m_opt.maxMessage);
        m_ws.write_buffer_bytes(256 * 1024);
        m_ws.binary(m_opt.binary);
        m_ws.auto_fragment(false);

        const auto onUpgraded = [this](boost::system::error_code e)
        {
            m_status = int(m_answer.result_int());

            if (e)
            {
                return over(m_answer.result_int() == 409   ? "taken"
                            : m_answer.result_int() >= 400 ? "refused"
                                                           : "disconnected");
            }

            opened();
            read();
        };

        m_ws.async_handshake(m_answer, m_target.hostHeader, m_target.path, onUpgraded);
    }

    void read()
    {
        const auto onRead = [this](boost::system::error_code e, std::size_t)
        {
            if (e)
            {
                return over("disconnected");
            }

            std::string result = beast::buffers_to_string(m_buffer.data());

            m_buffer.consume(m_buffer.size());
            received(std::move(result));
            read();
        };

        m_ws.async_read(m_buffer, onRead);
    }

    void write() override
    {
        if (!m_open || m_out.empty())
        {
            return;
        }

        const auto onWritten = [this](boost::system::error_code e, std::size_t)
        {
            return e ? over("disconnected") : wrote();
        };

        m_ws.async_write(asio::buffer(m_out.front()), onWritten);
    }

    void sayGoodbye() override
    {
        if (!m_open)
        {
            return m_io.stop();
        }

        m_open = false;

        const auto stopLoop = [this](boost::system::error_code)
        {
            m_io.stop();
        };

        m_ws.async_close(websocket::close_code::normal, stopLoop);
    }

    Client::Options m_opt;
    Target m_target;
    std::unique_ptr<asio::ssl::context> m_tls;
    tcp::resolver m_resolver;
    websocket::stream<Stream> m_ws;
    websocket::response_type m_answer;
    beast::flat_buffer m_buffer;
};

} // namespace updraft::ws
