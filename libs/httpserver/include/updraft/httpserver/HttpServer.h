#pragma once
#include "updraft/httpserver/Export.h"
#include "updraft/base/Json.h"

#include <atomic>
#include <chrono>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace updraft::http
{

// The query of a request target ("a=1&b=x%20y"). Names and values are percent-decoded; '+' is kept as '+'.
class UPDRAFT_HTTPSERVER_EXPORT Query
{
public:
    static Query parse(std::string_view raw);
    std::string value(std::string_view name) const; // the first item with that name, "" when absent
    bool has(std::string_view name) const;

    const std::string& raw() const
    {
        return m_raw;
    } // as it was sent, for what is read more strictly (base::FormFields)

private:
    std::string m_raw;
    std::vector<std::pair<std::string, std::string>> m_items;
};

// The other end of the connection, from the socket itself (never from a header, which the client writes).
struct UPDRAFT_HTTPSERVER_EXPORT Peer
{
    std::string address;   // numeric; an IPv4 client of an IPv6 socket is shown as IPv4
    std::string network;   // what limits count by: the IPv4 address, or the /64 an IPv6 client has to itself
    bool loopback = false; // this machine
    std::string site; // the /48 around an IPv6 network, which one customer may hold whole; for IPv4 the same as network
    static Peer v4(const unsigned char (&bytes)[4]);
    static Peer v6(const unsigned char (&bytes)[16]);
    static std::optional<Peer> of(const std::string& address); // written as a proxy writes it, also with a port
};

// The proxies in front of the server whose word about the client counts: addresses and networks ("10.0.0.5", "10.1.0.0/16", "fd00::/8").
class UPDRAFT_HTTPSERVER_EXPORT TrustedProxies
{
public:
    static std::optional<TrustedProxies> parse(const std::vector<std::string>& names, std::string* why);
    bool contains(const Peer& p) const;
    // Who is behind them: from the end of X-Forwarded-For back, the first address that is not one of these proxies. What stands before it the
    // client may have written itself. The peer when that is no trusted proxy, or when the header can't be read.
    Peer client(const Peer& peer, const std::string& forwardedFor) const;

private:
    struct Range
    {
        std::vector<unsigned char> bytes;
        int bits = 0;
    };

    std::vector<Range> m_ranges;
};

struct UPDRAFT_HTTPSERVER_EXPORT Request
{
    std::string method;
    std::string path; // percent-decoded, without the query
    Query query;
    std::map<std::string, std::string> headers; // lower-case names
    std::string body;
    Peer peer;               // who is connected: a proxy, when one stands in front
    Peer client;             // who asks, for limits and records: the peer, or whom a trusted proxy names
    bool openBefore = false; // a trusted proxy says that it got this without https

    std::string header(const std::string& name) const; // "" when absent
};

using Headers = std::vector<std::pair<std::string, std::string>>;

// The HTTP/1.1 request head and body from untrusted bytes, read by Boost.Beast's parser. Everything is checked and a
// request is refused whole: a malformed request line or header, a missing HTTP version, line ends other than CRLF, a
// repeated or non-numeric Content-Length and any Transfer-Encoding are Bad (chunked bodies are not supported); a body
// over the limit is TooLarge. Bytes after a complete request are ignored.
class UPDRAFT_HTTPSERVER_EXPORT RequestParser
{
public:
    enum class State
    {
        Incomplete,
        Complete,
        Bad,
        TooLarge
    };
    static State parse(std::string_view bytes, std::size_t maxBody, Request* out, std::string* why = nullptr);
};

// A single byte range from a Range header ("bytes=a-" or "bytes=a-b") over a body of `size` bytes. Anything else
// (several ranges, suffix ranges, junk) is ignored and the whole body is sent; a start at or past the end is unsatisfiable.
struct UPDRAFT_HTTPSERVER_EXPORT ByteRange
{
    std::uint64_t first = 0;
    std::uint64_t length = 0;
    enum class Kind
    {
        Whole,
        Part,
        Unsatisfiable
    };
    static Kind parse(std::string_view header, std::uint64_t size, ByteRange* out);
};

// An answer without an end, sent piece by piece (server-sent events). Any thread; once the client has gone, sending does nothing.
class UPDRAFT_HTTPSERVER_EXPORT Stream
{
public:
    virtual ~Stream() = default;
    virtual void send(std::string bytes) = 0;
    virtual void close() = 0; // after what was sent
    virtual bool open() const = 0;
    virtual std::size_t queued() const = 0; // bytes the client has not taken yet
};

// A request that became a WebSocket: whole messages both ways, sent in the order of the calls. Its functions are for any
// thread; its events come on the server's connection thread and must not block.
class UPDRAFT_HTTPSERVER_EXPORT WebSocket
{
public:
    using Message = std::shared_ptr<const std::string>;

    struct Options
    {
        std::size_t maxMessage = 64 * 1024;
        std::chrono::seconds idle{ 100 }; // without a word for this long it is over; it is pinged halfway
        bool binary = false;
        Headers headers{}; // more for the answer that accepts it
    };

    struct Events
    {
        std::function<void()> opened;
        // False: not now. The same message comes again, after resume() or with the next one; little more is read until then.
        std::function<bool(const Message&)> message;
        std::function<void(std::size_t queued)> sent; // a message has gone out; this much is waiting
        std::function<void()> closed;                 // once, however it ended, also when it never opened
    };

    virtual ~WebSocket() = default;
    virtual void send(Message m) = 0;
    virtual void resume() = 0;
    virtual void close(const std::string& why) = 0; // after what was sent
    virtual bool open() const = 0;
    virtual std::size_t queued() const = 0;
};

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
        virtual void write(std::string bytes) = 0; // the whole answer; the transport closes after sending it
        // The head now, the body as the client takes it. The default reads it whole, for transports that cannot stream.
        virtual void writeStreamed(std::string head, Body body);
        virtual void abort() = 0;
        virtual bool open() const = 0;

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

    void send(int status, std::string_view body, const Headers& headers = {}); // then closes the connection
    void sendJson(int status, const base::Json& body, Headers headers = {});
    // A file from disk, streamed (never held in memory): 200, 206 for a single Range, 416 past its end, 404 if it is
    // not a regular file that can be read. HEAD gets the head only. `held` is let go once the file has gone out or the
    // client has left (to count what is being sent).
    void sendFile(const std::string& path, const Request& request, Headers headers = {},
                  std::shared_ptr<void> held = {});
    // The head now, the rest through the stream. Null, and nothing sent, when the transport cannot or the client has gone.
    std::shared_ptr<Stream> stream(int status, const Headers& headers);
    // Accepts a request for a WebSocket (isUpgrade()). Null, and nothing sent, as above.
    std::shared_ptr<WebSocket> upgrade(const Request& request, WebSocket::Options options, WebSocket::Events events);
    static bool isUpgrade(const Request& request);
    void abort();           // drop the connection without an answer
    bool connected() const; // the client is still there and nothing was sent yet

private:
    std::shared_ptr<Connection> m_c;
    std::atomic<bool> m_answered{ false };
};

using ResponderPtr = std::shared_ptr<Responder>;

class Transport;

// One request per connection ("Connection: close"), which is all an installer, an agent or an admin tool needs.
// Requests larger than maxRequest bytes are answered 413 and never reach the handler.
//
// By default it runs on Boost.Asio with two threads of its own: one for the connections, one for the handlers, which are
// called one at a time. So a slow handler holds up other requests and no stream or WebSocket. Options::transport swaps the
// whole transport, for instance for Qt's (libs/httpserver_qt), which calls handlers on the thread that called start().
class UPDRAFT_HTTPSERVER_EXPORT HttpServer
{
public:
    struct Options
    {
        std::string bindAddress = "127.0.0.1";
        std::uint16_t port = 0;      // 0 = any free port
        std::string tlsCert, tlsKey; // PEM files: serve HTTPS
        std::size_t maxRequest = 64 * 1024;
        TrustedProxies proxies{};       // nobody: X-Forwarded-For is ignored, as anyone can write it
        std::size_t maxConnections = 0; // 0 = what the system's limit on open files leaves room for
        std::size_t maxUnasked =
            128; // connections of one network that have not sent their request yet; not for a trusted proxy
        std::chrono::seconds stalled{ 60 }; // so long may a client take nothing of an answer
        std::function<std::unique_ptr<Transport>(const Options&,
                                                 const std::function<void(const ResponderPtr&, const Request&)>&)>
            transport; // empty = Asio (+ OpenSSL)
    };

    // The handler answers through the responder (now or later; it may also abort it).
    using Handler = std::function<void(const ResponderPtr&, const Request&)>;
    using TransportFactory = decltype(Options::transport);

    HttpServer(Options o, Handler h);
    ~HttpServer();
    HttpServer(const HttpServer&) = delete;
    HttpServer& operator=(const HttpServer&) = delete;
    bool start(std::string* err);
    std::uint16_t port() const;

    std::string scheme() const { return m_opt.tlsCert.empty() ? "http" : "https"; }

    static std::string reasonPhrase(int status);
    static std::optional<base::Json> parseObject(std::string_view body);
    // "Authorization: Bearer <token>", compared in constant time. An empty token never matches.
    static bool bearerMatches(const Request& r, std::string_view token);

private:
    struct Impl;
    Options m_opt;
    Handler m_handler;
    std::unique_ptr<Impl> m;
};

} // namespace updraft::http
