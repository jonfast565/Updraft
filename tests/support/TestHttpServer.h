// +--------------------------------------------------------------------------------------------------+
// | File:        TestHttpServer.h                                                                    |
// | Description: A small HTTP server whose handler writes each reply itself, to pace, cut short or   |
// |              stall it.                                                                           |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
// A small HTTP/1.1 server for the fakes (FakeGitHub, StaticHost): one request per connection, read and checked by
// http::RequestParser, answered by a handler that writes the reply itself, so a fake can pace a body, stop half way
// or go silent. It runs an io::EventLoop on its own thread; the handler and Connection calls run there.
#include "updraft/httpserver/Request.h"
#include "updraft/io/EventLoop.h"

#include <chrono>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <thread>

namespace updraft::test
{

class TestHttpServer
{
public:
    struct Request
    {
        std::string method;
        std::string target;                         // as sent: path and query, still percent-encoded
        std::map<std::string, std::string> headers; // lower-case names
        std::string body;
        std::string header(const std::string& name) const; // "" when absent
    };

    // One client connection. Bytes written go out in order; close() ends the connection once they have gone (FIN).
    class Connection
    {
    public:
        void write(std::string_view bytes);
        void close();
        // Runs `fn` on the server thread after `delay`, unless the connection has closed by then.
        void after(std::chrono::milliseconds delay, std::function<void()> fn);

        bool isOpen() const { return m_fd >= 0; }

    private:
        friend class TestHttpServer;

        Connection(TestHttpServer& server, int fd)
            : m_server(server),
              m_fd(fd)
        {}

        void onEvents(int events);
        void readSome();
        void flush();
        void shut();
        void dispatch();
        TestHttpServer& m_server;
        int m_fd;
        io::Reactor::Id m_watch = 0;
        std::string m_in;
        std::string m_out;
        bool m_dispatched = false;
        bool m_continued = false;
        bool m_closing = false;
    };

    using Handler = std::function<void(const std::shared_ptr<Connection>&, const Request&)>;

    explicit TestHttpServer(Handler handler)
        : m_handler(std::move(handler))
    {}

    ~TestHttpServer();
    TestHttpServer(const TestHttpServer&) = delete;
    TestHttpServer& operator=(const TestHttpServer&) = delete;

    bool start(); // 127.0.0.1 on a free port

    // Runs it on the server's thread, where what is done with a connection belongs.
    void run(std::function<void()> work) { m_loop.post(std::move(work)); }

    std::uint16_t port() const { return m_port; }

    std::string baseUrl() const { return "http://127.0.0.1:" + std::to_string(m_port) + "/"; }

    // The handler's lock: held while it runs; take it to read or change what the handler uses.
    std::mutex& mutex() { return m_mutex; }

    static std::string statusLine(int status); // "HTTP/1.1 200 OK\r\n"

private:
    static std::string lower(std::string s);

    void onAccept();
    void drop(int fd);

    Handler m_handler;
    io::EventLoop m_loop;
    std::thread m_thread;
    std::mutex m_mutex;
    int m_listen = -1;
    std::uint16_t m_port = 0;
    io::Reactor::Id m_listenWatch = 0;
    std::map<int, std::shared_ptr<Connection>> m_connections;
};

} // namespace updraft::test
