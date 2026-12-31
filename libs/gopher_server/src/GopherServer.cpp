#include "updraft/gopher_server/GopherServer.h"
#include "updraft/base/Fs.h"
#include "updraft/base/ThreadHandle.h"

#include <boost/asio.hpp>

#include <algorithm>
#include <array>
#include <atomic>
#include <filesystem>
#include <fstream>
#include <set>
#include <utility>

namespace updraft::gopher
{

namespace asio = boost::asio;
using asio::ip::tcp;
using boost::system::error_code;
using namespace std::chrono_literals;

class GopherServer::Impl
{
public:
    Impl(Options o, Find f)
        : m_opt(std::move(o)),
          m_find(std::move(f))
    {}

    ~Impl()
    {
        if (!m_thread.started())
        {
            return;
        }

        const auto stopAll = [this]
        {
            const auto all = std::exchange(m_all, {});
            for (const auto& c : all)
            {
                c->drop();
            }

            m_io.stop();
        };

        asio::post(m_io, stopAll);
        m_thread.wait();
    }

    bool start(std::string* err)
    {
        error_code error;
        const auto address = asio::ip::make_address(m_opt.bindAddress, error);

        if (error)
        {
            *err = "not a numeric address to listen on: " + m_opt.bindAddress;

            return false;
        }

        const tcp::endpoint at(address, m_opt.port);

        m_listener.open(at.protocol(), error);

        if (!error)
        {
            claim(error);
        }

        if (!error)
        {
            m_listener.bind(at, error);
        }

        if (!error)
        {
            m_listener.listen(asio::socket_base::max_listen_connections, error);
        }

        if (!error)
        {
            m_port = m_listener.local_endpoint(error).port();
        }

        if (error)
        {
            *err = "cannot listen on " + m_opt.bindAddress + ':' + std::to_string(m_opt.port) + ": " + error.message();

            return false;
        }

        accept();

        const auto work = [this]
        {
            m_io.run();
        };

        m_thread.start(work);
        return true;
    }

    std::uint16_t port() const { return m_port; }

private:
    class Connection : public std::enable_shared_from_this<Connection>
    {
    public:
        Connection(Impl& all, tcp::socket s, std::string from)
            : m_all(all),
              m_socket(std::move(s)),
              m_timer(m_socket.get_executor()),
              m_from(std::move(from))
        {}

        const std::string& from() const { return m_from; }

        void drop()
        {
            error_code ignored;

            m_timer.cancel();
            m_socket.close(ignored);
        }

    private:
        // `f` while this connection exists
        template <class F>
        auto then(F f)
        {
            return [self = shared_from_this(), f = std::move(f)](error_code e, std::size_t n) mutable
            {
                f(e, n);
            };
        }

    public:
        void start()
        {
            limit();

            const auto seen = [this](error_code e, std::size_t n)
            {
                if (e)
                {
                    return end(); // gone, or too long
                }

                m_line.resize(n);
                answer();
            };

            asio::async_read_until(m_socket, asio::dynamic_buffer(m_line, kLongestRequest), '\n', then(seen));
        }

    private:
        void limit()
        {
            m_timer.expires_after(m_all.m_opt.patience);

            auto endOnTimeout = [self = shared_from_this()](error_code e)
            {
                if (!e)
                {
                    self->end();
                }
            };

            m_timer.async_wait(std::move(endOnTimeout));
        }

        void answer()
        {
            const std::string selector =
                m_line.substr(0, m_line.find_first_of("\t\r\n")); // after a tab comes what this has no use for
            const auto path = m_all.m_find(selector);
            std::error_code ec;
            if (path && std::filesystem::is_regular_file(base::Fs::path(*path), ec))
            {
                m_file.open(base::Fs::path(*path), std::ios::binary);
            }

            if (m_file.is_open())
            {
                return next();
            }

            static const std::string kNone = "3There is no such file here\t\terror.host\t1\r\n.\r\n";

            limit();

            const auto seen = [this](error_code, std::size_t)
            {
                goodbye();
            };

            asio::async_write(m_socket, asio::buffer(kNone), then(seen));
        }

        void next()
        {
            m_file.read(m_block.data(), std::streamsize(m_block.size()));

            const std::size_t n = std::size_t(m_file.gcount());

            if (n == 0)
            {
                return m_file.bad() ? end() : goodbye();
            }

            limit();

            const auto seen = [this](error_code e, std::size_t)
            {
                return e ? end() : next();
            };

            asio::async_write(m_socket, asio::buffer(m_block.data(), n), then(seen));
        }

        // Closing at once could take back what is still on its way: first the other side has to be done.
        void goodbye()
        {
            error_code ignored;

            m_socket.shutdown(tcp::socket::shutdown_send, ignored);
            limit();
            drain();
        }

        void drain()
        {
            const auto seen = [this](error_code e, std::size_t)
            {
                return e ? end() : drain();
            };

            m_socket.async_read_some(asio::buffer(m_block), then(seen));
        }

        void end()
        {
            const auto self = shared_from_this();

            drop();
            m_all.m_all.erase(self);
        }

        Impl& m_all;
        tcp::socket m_socket;
        asio::steady_timer m_timer;
        std::string m_from;
        std::string m_line;
        std::ifstream m_file;
        std::array<char, 16 * 1024> m_block;
    };

    // The port is this program's alone, and free again right after a restart.
    void claim(error_code& e)
    {
#ifdef _WIN32
        m_listener.set_option(asio::detail::socket_option::boolean<SOL_SOCKET, SO_EXCLUSIVEADDRUSE>(true), e);
#else
        m_listener.set_option(tcp::acceptor::reuse_address(true), e);
#endif
    }

    void accept()
    {
        const auto onAccepted = [this](error_code e, tcp::socket s)
        {
            if (e == asio::error::operation_aborted)
            {
                return;
            }

            if (e)
            {
                // out of file handles, most likely: trying again at once would only spin
                m_pause.expires_after(100ms);

                const auto acceptAgain = [this](error_code stopped)
                {
                    if (!stopped)
                    {
                        accept();
                    }
                };

                return m_pause.async_wait(acceptAgain);
            }

            begin(std::move(s));
            accept();
        };

        m_listener.async_accept(onAccepted);
    }

    void begin(tcp::socket s)
    {
        error_code error;
        const auto peer = s.remote_endpoint(error);

        if (error)
        {
            return;
        }

        const std::string from = peer.address().to_string();

        const auto hasFrom = [&](const auto& c)
        {
            return c->from() == from;
        };

        const auto same = std::size_t(std::ranges::count_if(m_all, hasFrom));
        if (m_all.size() >= m_opt.maxConnections || same >= m_opt.maxPerAddress)
        {
            return; // closes it
        }

        const auto connection = std::make_shared<Connection>(*this, std::move(s), from);

        m_all.insert(connection);
        connection->start();
    }

    const Options m_opt;
    const Find m_find;
    asio::io_context m_io{ 1 };
    tcp::acceptor m_listener{ m_io };
    asio::steady_timer m_pause{ m_io };
    std::set<std::shared_ptr<Connection>> m_all;
    std::atomic<std::uint16_t> m_port{ 0 };
    base::ThreadHandle m_thread;
};

GopherServer::GopherServer(Options options, Find find)
    : m(std::make_unique<Impl>(std::move(options), std::move(find)))
{}

GopherServer::~GopherServer() = default;

bool GopherServer::start(std::string* err)
{
    return m->start(err);
}

std::uint16_t GopherServer::port() const
{
    return m->port();
}

} // namespace updraft::gopher
