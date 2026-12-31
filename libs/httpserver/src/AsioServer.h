// +--------------------------------------------------------------------------------------------------+
// | File:        AsioServer.h                                                                        |
// | Description: The HTTP server on Asio, with TLS, limits on connections and a thread apart for the |
// |              handlers.                                                                           |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "Gate.h"
#include "Peerless.h"
#include "updraft/base/ThreadHandle.h"
#include "updraft/httpserver/HttpServer.h"
#include "updraft/httpserver/Transport.h"

#ifndef _WIN32
#include <sys/socket.h>
#endif
#include <boost/asio.hpp>
#include <boost/asio/ssl.hpp>
#include <boost/beast.hpp>
#include <boost/beast/ssl.hpp>
#include <boost/beast/websocket.hpp>
#include <boost/beast/websocket/ssl.hpp>
#include <map>
#include <set>

namespace updraft::http
{

namespace asio = boost::asio;
namespace beast = boost::beast;

class AsioServer final : public Transport
{
    using tcp = asio::ip::tcp;
    using Everyone = std::set<std::shared_ptr<Peerless>>;

public:
    AsioServer(const HttpServer::Options& o, const HttpServer::Handler& h);

    ~AsioServer() override;

    bool start(std::string* err) override;

    std::uint16_t port() const override { return m_port; }

private:
    // What goes wrong with one request ends that request, and not the server.
    static void answer(const HttpServer::Handler& h, const ResponderPtr& r, const Request& q);

    // Some file handles stay free for the database, for files and for connections of our own.
    static std::size_t room();

    // A place among those of its network that have not asked for anything yet; null when there is none.
    std::shared_ptr<void> seatFor(const Peer& peer);

    void accept();

    // Out of file handles: trying again at once would only spin.
    void acceptLater();

    void begin(tcp::socket s);

    template <class C>
    void add(const std::shared_ptr<C>& c, Peer peer, std::shared_ptr<void> seat)
    {
        m_all.insert(c);
        c->start(m_opt, m_handler, m_gate, std::move(peer), std::move(seat));
    }

    const HttpServer::Options& m_opt;
    HttpServer::Handler m_handler; // calls the real one on m_work
    std::shared_ptr<Gate> m_gate = std::make_shared<Gate>();
    std::unique_ptr<asio::ssl::context> m_tls;
    const std::size_t m_room = m_opt.maxConnections ? m_opt.maxConnections : room();
    std::shared_ptr<std::map<std::string, std::size_t>> m_unasked =
        std::make_shared<std::map<std::string, std::size_t>>(); // on the loop's thread
    asio::io_context m_io{ 1 };
    tcp::acceptor m_listener;
    asio::steady_timer m_pause{ m_io };
    Everyone m_all;
    asio::thread_pool m_work{ 1 };
    std::atomic<std::uint16_t> m_port{ 0 };
    base::ThreadHandle m_thread;
};

} // namespace updraft::http
