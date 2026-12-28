#include "AsioServer.h"

#include "Connection.h"
#include "Socket.h"
#include "updraft/httpserver/HttpServer.h"
#include "updraft/tls_openssl/OpenSsl.h"

#ifdef _MSC_VER
#pragma warning(disable : 4702) // unreachable code in the templates of Beast
#endif
#include <boost/asio.hpp>
#include <boost/asio/ssl.hpp>
#include <boost/beast.hpp>
#include <boost/beast/ssl.hpp>
#include <boost/beast/websocket.hpp>
#include <boost/beast/websocket/ssl.hpp>
#include <algorithm>
#include <iostream>
#include <mutex>
#include <thread>
#include <exception>
#ifndef _WIN32
#include <sys/resource.h>
#endif

namespace updraft::http
{

namespace
{

namespace asio = boost::asio;
namespace beast = boost::beast;
using namespace std::chrono_literals;

}

AsioServer::AsioServer(const HttpServer::Options& o, const HttpServer::Handler& h)
    : m_opt(o),
      m_listener(m_io)
{
    m_handler = [this, h](const ResponderPtr& r, const Request& q)
    {
        auto body = [h, r, q]
        {
            answer(h, r, q);
        };

        asio::post(m_work, std::move(body));
    };
}

AsioServer::~AsioServer()
{
    {
        const std::lock_guard guard(m_gate->lock);

        m_gate->io = nullptr;
    }

    m_work.stop(); // a handler that is running ends; those waiting are not called
    m_work.join();

    if (!m_thread.joinable())
    {
        return;
    }

    const auto body = [this]
    {
        while (!m_all.empty())
        {
            const auto first = *m_all.begin();

            first->drop();
            m_all.erase(first);
        }

        m_io.stop();
    };

    asio::post(m_io, body);
    m_thread.join();
}

bool AsioServer::start(std::string* err)
{
    if (!m_opt.tlsCert.empty())
    {
        SSL_CTX* serverContext = tls::OpenSsl::serverContext(m_opt.tlsCert, m_opt.tlsKey, err);

        if (!serverContext)
        {
            return false;
        }

        m_tls = std::make_unique<asio::ssl::context>(serverContext); // its own from here on
    }

    const int fd = Socket::listenOn(m_opt.bindAddress, m_opt.port, err);

    if (fd < 0)
    {
        return false;
    }

    m_port = Socket::localPort(fd);

    boost::system::error_code error;

    m_listener.assign(Socket::isV6(fd) ? tcp::v6() : tcp::v4(), tcp::acceptor::native_handle_type(fd), error);

    if (error)
    {
        *err = "cannot listen: " + error.message();

        Socket::close(fd);
        return false;
    }

    m_gate->io = &m_io;
    accept();

    const auto work = [this]
    {
        m_io.run();
    };

    m_thread = std::thread(work);
    return true;
}

void AsioServer::answer(const HttpServer::Handler& h, const ResponderPtr& r, const Request& q)
{
    try
    {
        h(r, q);
    }
    catch (const std::exception& e)
    {
        std::cerr << "error: " << q.method << " failed: " << e.what() << "\n";
        r->sendJson(500, base::Json().set("ok", false).set("message", "the server could not answer that"));
    }
}

std::size_t AsioServer::room()
{
    constexpr std::size_t kMost = 20000;
    constexpr std::size_t kReserve = 96;

#ifndef _WIN32
    rlimit files{};
    if (getrlimit(RLIMIT_NOFILE, &files) == 0 && files.rlim_cur != RLIM_INFINITY)
    {
        return std::min<std::size_t>(kMost, files.rlim_cur > 2 * kReserve ? std::size_t(files.rlim_cur) - kReserve
                                                                          : std::size_t(files.rlim_cur) / 2);
    }
#endif

    return kMost;
}

std::shared_ptr<void> AsioServer::seatFor(const Peer& peer)
{
    const std::string who = peer.network;

    if (m_all.size() >= m_room || (!m_opt.proxies.contains(peer) && (*m_unasked)[who] >= m_opt.maxUnasked))
    {
        return nullptr;
    }

    ++(*m_unasked)[who];

    auto releaseCount = [counts = m_unasked, who](void*)
    {
        if (--(*counts)[who] == 0)
        {
            counts->erase(who);
        }
    };

    return std::shared_ptr<void>(nullptr, std::move(releaseCount));
}

void AsioServer::accept()
{
    const auto onAccepted = [this](boost::system::error_code e, tcp::socket s)
    {
        if (e == asio::error::operation_aborted)
        {
            return;
        }

        if (!e)
        {
            begin(std::move(s));
        }
        else if (e == asio::error::no_descriptors)
        {
            return acceptLater();
        }

        accept();
    };

    m_listener.async_accept(onAccepted);
}

void AsioServer::acceptLater()
{
    m_pause.expires_after(100ms);

    const auto acceptAgain = [this](boost::system::error_code e)
    {
        if (!e)
        {
            accept();
        }
    };

    m_pause.async_wait(acceptAgain);
}

void AsioServer::begin(tcp::socket s)
{
    boost::system::error_code ignored;

    s.set_option(tcp::no_delay(true), ignored);

    Peer peer = Socket::peerOf(int(s.native_handle()));
    std::shared_ptr<void> seat = seatFor(peer);

    if (!seat.use_count())
    {
        return; // hung up on
    }

    beast::tcp_stream stream(std::move(s));
    if (m_tls)
    {
        add(std::make_shared<Connection<asio::ssl::stream<beast::tcp_stream>>>(m_all, std::move(stream), *m_tls),
            std::move(peer), std::move(seat));
    }
    else
    {
        add(std::make_shared<Connection<beast::tcp_stream>>(m_all, std::move(stream)), std::move(peer),
            std::move(seat));
    }
}

} // namespace updraft::http
