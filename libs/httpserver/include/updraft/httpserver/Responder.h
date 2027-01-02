// +--------------------------------------------------------------------------------------------------+
// | File:        Responder.h                                                                         |
// | Description: The answer side of one request.                                                     |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"
#include "updraft/httpserver/Export.h"
#include "updraft/httpserver/Request.h"
#include "updraft/httpserver/Stream.h"
#include "updraft/httpserver/WebSocket.h"

#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <string_view>

namespace updraft::http
{

// The answer side of one request. A handler answers now or keeps the responder and answers later, from any thread;
// once the client has gone, answering does nothing. Handlers never see the connection itself.
class UPDRAFT_HTTPSERVER_EXPORT Responder
{
public:
    // What a transport provides for one connection. Exported on its own: MSVC does not export nested classes.
    class UPDRAFT_HTTPSERVER_EXPORT Connection
    {
    public:
        // A body read piece by piece: read() fills up to `size` bytes and returns how many, 0 or less on an error.
        struct Body
        {
            std::function<long(char*, std::size_t)> read;
            std::uint64_t length = 0;
        };

        virtual ~Connection() = default;
        virtual void write(std::string bytes) = 0; // the whole answer; then the transport closes, unless it stays()
        // The head now, the body as the client takes it. The default reads it whole, for transports that cannot stream.
        virtual void writeStreamed(std::string head, Body body);
        virtual void abort() = 0;
        virtual bool open() const = 0;

        // Whether the client may send its next request over this connection once it has the answer.
        virtual bool stays() const { return false; }

        // Null in a transport without them.
        virtual std::shared_ptr<Stream> stream(std::string head)
        {
            (void)head;
            return nullptr;
        }

        virtual std::shared_ptr<WebSocket> upgrade(const Request& r, WebSocket::Options o, WebSocket::Events e)
        {
            (void)r;
            (void)o;
            (void)e;
            return nullptr;
        }
    };

    explicit Responder(std::shared_ptr<Connection> c);
    ~Responder();
    Responder(const Responder&) = delete;
    Responder& operator=(const Responder&) = delete;

    void send(int status, std::string_view body, const Headers& headers = {});
    void sendJson(int status, const base::Json& body, Headers headers = {});
    // A file from disk, streamed (never held in memory): 200, 206 for a single Range, 416 past its end, 404 if it is
    // not a regular file that can be read. HEAD gets the head only. `held` is let go once the file has gone out or the
    // client has left (to count what is being sent).
    void sendFile(const std::string& path, const Request& request, Headers headers = {},
                  std::shared_ptr<void> held = {});
    // The head now, the rest through the stream. Null, and nothing sent, when the transport cannot or the client has
    // gone.
    std::shared_ptr<Stream> stream(int status, const Headers& headers);
    // Accepts a request for a WebSocket (isUpgrade()). Null, and nothing sent, as above.
    std::shared_ptr<WebSocket> upgrade(const Request& request, WebSocket::Options options, WebSocket::Events events);
    static bool isUpgrade(const Request& request);
    void abort();           // drop the connection without an answer
    bool connected() const; // the client is still there and nothing was sent yet

private:
    std::string lengthAndEnd(std::uint64_t length) const; // the last lines of a head

    std::shared_ptr<Connection> m_c;
    std::atomic<bool> m_answered{ false };
};

} // namespace updraft::http
