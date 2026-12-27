#include "updraft/httpserver/HttpServer.h"

#include "AsioTransport.h"
#include "updraft/httpserver/Transport.h"
#include "updraft/base/Text.h"
#include "updraft/base/Url.h"

#include <boost/asio/ip/address.hpp>
#include <boost/beast/http/parser.hpp>
#include <boost/beast/http/string_body.hpp>

#include <algorithm>
#include <cctype>
#include <charconv>
#include <cstdint>
#include <filesystem>
#include <fstream>

namespace updraft::http
{

Query Query::parse(std::string_view raw)
{
    Query q;
    q.m_raw = raw;

    std::size_t start = 0;
    while (start <= raw.size())
    {
        const std::size_t end = std::min(raw.find('&', start), raw.size());

        const std::string_view item = raw.substr(start, end - start);
        if (!item.empty())
        {
            const std::size_t eq = item.find('=');
            q.m_items.emplace_back(base::Url::percentDecode(item.substr(0, eq)),
                                   eq == std::string_view::npos ? std::string()
                                                                : base::Url::percentDecode(item.substr(eq + 1)));
        }

        start = end + 1;
    }

    return q;
}

std::string Query::value(std::string_view name) const
{
    for (const auto& [k, v] : m_items)
    {
        if (k == name)
        {
            return v;
        }
    }

    return {};
}

bool Query::has(std::string_view name) const
{
    for (const auto& item : m_items)
    {
        if (item.first == name)
        {
            return true;
        }
    }

    return false;
}

Peer Peer::v4(const unsigned char (&b)[4])
{
    std::string text = std::to_string(b[0]);

    for (int i = 1; i < 4; ++i)
    {
        text += "." + std::to_string(b[i]);
    }

    return { text, text, b[0] == 127, text };
}

Peer Peer::v6(const unsigned char (&b)[16])
{
    static constexpr unsigned char mapped[12] = { 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0xff, 0xff },
                                   one[16] = { 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1 };

    if (std::equal(mapped, mapped + 12, b))
    {
        return v4({ b[12], b[13], b[14], b[15] });
    }

    static const char digits[] = "0123456789abcdef";
    std::string text;

    for (int i = 0; i < 16; ++i)
    {
        if (i > 0 && i % 2 == 0)
        {
            text += ':';
        }

        text += digits[b[i] >> 4];
        text += digits[b[i] & 15];
    }

    return { text, text.substr(0, 19) + "::/64", std::equal(one, one + 16, b), text.substr(0, 14) + "::/48" };
}

std::optional<Peer> Peer::of(const std::string& address)
{
    std::string text(base::Text::trimmed(address));

    const auto colon = text.find(':');
    if (text.starts_with('['))
    {
        text = text.substr(1, text.find(']') == std::string::npos ? std::string::npos : text.find(']') - 1);
    }
    else if (colon != std::string::npos && text.find(':', colon + 1) == std::string::npos)
    {
        text.resize(colon);
    }

    boost::system::error_code ec;
    const auto a = boost::asio::ip::make_address(text, ec);

    if (ec)
    {
        return std::nullopt;
    }

    if (a.is_v4())
    {
        unsigned char b[4];
        std::ranges::copy(a.to_v4().to_bytes(), b);
        return v4(b);
    }

    unsigned char b[16];
    std::ranges::copy(a.to_v6().to_bytes(), b);
    return v6(b);
}

namespace
{

std::vector<unsigned char> bytesOf(const Peer& p)
{
    boost::system::error_code ec;
    const auto a = boost::asio::ip::make_address(p.address, ec);

    if (ec)
    {
        return {};
    }

    if (a.is_v4())
    {
        const auto b = a.to_v4().to_bytes();
        return { b.begin(), b.end() };
    }

    const auto b = a.to_v6().to_bytes();
    return { b.begin(), b.end() };
}

}

std::optional<TrustedProxies> TrustedProxies::parse(const std::vector<std::string>& names, std::string* why)
{
    TrustedProxies out;

    for (const std::string& name : names)
    {
        const auto slash = name.find('/');

        const auto p = name.find('[') == std::string::npos ? Peer::of(name.substr(0, slash)) : std::nullopt;
        Range r
        {
            p ? bytesOf(*p) : std::vector<unsigned char>{},
            0
        };

        r.bits = int(r.bytes.size()) * 8;
        std::int64_t bits = r.bits;

        if (r.bytes.empty() || (slash != std::string::npos &&
                                (!base::Text::toInt64(name.substr(slash + 1), &bits) || bits < 1 || bits > r.bits)))
        {
            *why = "'" + name + "' is no address or network, such as 10.0.0.5 or 10.1.0.0/16";
            return std::nullopt;
        }

        r.bits = int(bits);
        out.m_ranges.push_back(std::move(r));
    }

    return out;
}

bool TrustedProxies::contains(const Peer& p) const
{
    if (m_ranges.empty())
    {
        return false;
    }

    const auto bytes = bytesOf(p);
    return std::ranges::any_of(m_ranges,
                               [&](const Range& r)
                               {
                                   if (r.bytes.size() != bytes.size())
                                   {
                                       return false;
                                   }

                                   for (int i = 0; i < r.bits; ++i)
                                   {
                                       if (((r.bytes[std::size_t(i / 8)] ^ bytes[std::size_t(i / 8)]) >> (7 - i % 8)) &
                                           1)
                                       {
                                           return false;
                                       }
                                   }

                                   return true;
                               });
}

Peer TrustedProxies::client(const Peer& peer, const std::string& forwardedFor) const
{
    Peer at = peer;

    auto names = base::Text::split(forwardedFor, ',');
    while (!names.empty() && contains(at))
    {
        const auto before = Peer::of(names.back());

        if (!before)
        {
            return at;
        }

        at = *before;
        names.pop_back();
    }

    return at;
}

std::string Request::header(const std::string& name) const
{
    const auto it = headers.find(name);
    return it == headers.end() ? std::string() : it->second;
}

Responder::Responder(std::shared_ptr<Connection> c)
    : m_c(std::move(c))
{}

Responder::~Responder() = default;

bool Responder::connected() const
{
    return !m_answered && m_c->open();
}

void Responder::send(int status, std::string_view body, const Headers& headers)
{
    if (!m_c->open() || m_answered.exchange(true))
    {
        return;
    }

    std::string out = "HTTP/1.1 " + std::to_string(status) + ' ' + HttpServer::reasonPhrase(status) + "\r\n";

    for (const auto& [k, v] : headers)
    {
        out += k + ": " + v + "\r\n";
    }

    out += "Content-Length: " + std::to_string(body.size()) + "\r\nConnection: close\r\n\r\n";
    out += body;
    m_c->write(std::move(out));
}

ByteRange::Kind ByteRange::parse(std::string_view header, std::uint64_t size, ByteRange* out)
{
    *out = { 0, size };
    constexpr std::string_view unit = "bytes=";

    if (!header.starts_with(unit))
    {
        return Kind::Whole;
    }

    header.remove_prefix(unit.size());
    const std::size_t dash = header.find('-');

    if (dash == 0 || dash == std::string_view::npos || header.find(',') != std::string_view::npos)
    {
        return Kind::Whole;
    }

    std::uint64_t first = 0, last = 0;
    const auto a = header.substr(0, dash), b = header.substr(dash + 1);

    if (std::from_chars(a.data(), a.data() + a.size(), first).ptr != a.data() + a.size())
    {
        return Kind::Whole;
    }

    const bool open = b.empty();

    if (!open && (std::from_chars(b.data(), b.data() + b.size(), last).ptr != b.data() + b.size() || last < first))
    {
        return Kind::Whole;
    }

    if (first >= size)
    {
        return Kind::Unsatisfiable;
    }

    *out = { first, (open ? size - 1 : std::min(last, size - 1)) - first + 1 };
    return Kind::Part;
}

void Responder::Connection::writeStreamed(std::string head, Body body)
{
    std::string all = std::move(head);

    char buf[256 * 1024];
    for (std::uint64_t left = body.length; left > 0;)
    {
        const long n = body.read(buf, std::size_t(std::min<std::uint64_t>(left, sizeof buf)));

        if (n <= 0)
        {
            return abort();
        }

        all.append(buf, std::size_t(n));
        left -= std::uint64_t(n);
    }

    write(std::move(all));
}

void Responder::sendFile(const std::string& path, const Request& request, Headers headers, std::shared_ptr<void> held)
{
    std::error_code ec;
    const bool regular = std::filesystem::is_regular_file(path, ec);
    const std::uint64_t size = regular ? std::filesystem::file_size(path, ec) : 0;
    auto file = std::make_shared<std::ifstream>(path, std::ios::binary);

    if (!regular || ec || !*file)
    {
        return send(404, "not found\n");
    }

    ByteRange range;
    const auto kind = ByteRange::parse(request.header("range"), size, &range);

    if (kind == ByteRange::Kind::Unsatisfiable)
    {
        return send(416, "", { { "Content-Range", "bytes */" + std::to_string(size) } });
    }

    if (!m_c->open() || m_answered.exchange(true))
    {
        return;
    }

    const int status = kind == ByteRange::Kind::Part ? 206 : 200;
    std::string head = "HTTP/1.1 " + std::to_string(status) + ' ' + HttpServer::reasonPhrase(status) + "\r\n";
    headers.insert(headers.begin(), { "Accept-Ranges", "bytes" });

    if (kind == ByteRange::Kind::Part)
    {
        headers.emplace_back("Content-Range", "bytes " + std::to_string(range.first) + '-' +
                                                  std::to_string(range.first + range.length - 1) + '/' +
                                                  std::to_string(size));
    }

    for (const auto& [k, v] : headers)
    {
        head += k + ": " + v + "\r\n";
    }

    head += "Content-Length: " + std::to_string(range.length) + "\r\nConnection: close\r\n\r\n";

    if (request.method == "HEAD")
    {
        return m_c->write(std::move(head));
    }

    file->seekg(std::streamoff(range.first));
    const auto read = [file, held = std::move(held)](char* buf, std::size_t n) -> long
    {
        file->read(buf, std::streamsize(n));
        return long(file->gcount());
    };

    m_c->writeStreamed(std::move(head), { read, range.length });
}

void Responder::sendJson(int status, const base::Json& body, Headers headers)
{
    headers.insert(headers.begin(), { "Content-Type", "application/json" });
    send(status, body.dump(), headers);
}

std::shared_ptr<Stream> Responder::stream(int status, const Headers& headers)
{
    if (!m_c->open() || m_answered)
    {
        return nullptr;
    }

    std::string head = "HTTP/1.1 " + std::to_string(status) + ' ' + HttpServer::reasonPhrase(status) + "\r\n";

    for (const auto& [k, v] : headers)
    {
        head += k + ": " + v + "\r\n";
    }

    auto s = m_c->stream(head + "Connection: close\r\n\r\n"); // it ends with the connection

    if (s)
    {
        m_answered = true;
    }

    return s;
}

std::shared_ptr<WebSocket> Responder::upgrade(const Request& request, WebSocket::Options options,
                                              WebSocket::Events events)
{
    if (!m_c->open() || m_answered || !isUpgrade(request))
    {
        return nullptr;
    }

    auto w = m_c->upgrade(request, options, std::move(events));

    if (w)
    {
        m_answered = true;
    }

    return w;
}

bool Responder::isUpgrade(const Request& r)
{
    return r.method == "GET" && base::Text::lower(r.header("upgrade")) == "websocket" &&
           !r.header("sec-websocket-key").empty();
}

void Responder::abort()
{
    m_answered = true;
    m_c->abort();
}

namespace
{

namespace beast = boost::beast;
namespace bhttp = boost::beast::http;

// One request through Beast's parser, turned into a Request (lower-case header names; the last of a repeated header
// wins). The parser does the HTTP grammar and the Content-Length rules; the rules of this server are added here.
class BeastRequest
{
public:
    using State = RequestParser::State;

    // *body: how long the body is, once the head is there.
    static State parse(std::string_view bytes, std::size_t maxBody, Request* out, std::string* why,
                       std::size_t* body = nullptr)
    {
        bhttp::request_parser<bhttp::string_body> p;
        p.eager(true);
        p.header_limit(std::uint32_t(std::min<std::size_t>(bytes.size() + 1, 1u << 20)));
        p.body_limit(maxBody);

        beast::error_code ec;
        std::size_t used = 0;
        while (!p.is_done())
        {
            const std::size_t n = p.put(boost::asio::buffer(bytes.data() + used, bytes.size() - used), ec);
            used += n;

            if (ec == bhttp::error::need_more && !p.is_header_done())
            {
                return State::Incomplete;
            }

            if (ec == bhttp::error::need_more)
            {
                ec = {};
            }

            if (ec == bhttp::error::body_limit)
            {
                return refuse(State::TooLarge, "request too large", why);
            }

            if (ec)
            {
                return refuse(State::Bad, ec.message(), why);
            }

            if (p.is_header_done() && p.get().count(bhttp::field::transfer_encoding))
            {
                return refuse(State::Bad, "Transfer-Encoding is not supported", why); // never guess the length
            }

            // Beast lets identical copies through (RFC 9110); two lengths are refused here whatever they say
            if (p.is_header_done() && p.get().count(bhttp::field::content_length) > 1)
            {
                return refuse(State::Bad, "more than one Content-Length", why);
            }

            if (body && p.is_header_done())
            {
                *body = std::size_t(p.content_length().value_or(0));
            }

            if (n == 0 && !p.is_done())
            {
                return State::Incomplete;
            }
        }

        return fill(p.release(), out, why);
    }

private:
    static State refuse(State s, std::string reason, std::string* why)
    {
        if (why)
        {
            *why = std::move(reason);
        }

        return s;
    }

    static State fill(bhttp::request<bhttp::string_body>&& m, Request* out, std::string* why)
    {
        const std::string_view target = m.target();

        if (target.empty() || target.find_first_of(" \t") != std::string_view::npos)
        {
            return refuse(State::Bad, "bad request target", why);
        }

        Request r;
        r.method = std::string(m.method_string());
        const std::size_t q = target.find('?');
        r.path = base::Url::percentDecode(target.substr(0, q));

        if (q != std::string_view::npos)
        {
            r.query = Query::parse(target.substr(q + 1));
        }

        for (const auto& f : m)
        {
            std::string name(f.name_string());

            for (char& ch : name)
            {
                ch = char(std::tolower(static_cast<unsigned char>(ch)));
            }

            std::string& kept = r.headers[name];
            kept = name == "x-forwarded-for" && !kept.empty()
                       ? kept + "," + std::string(f.value())
                       : std::string(f.value()); // one list, however it is spread
        }

        r.body = std::move(m.body());
        *out = std::move(r);
        return State::Complete;
    }
};

} // namespace

RequestParser::State RequestParser::parse(std::string_view bytes, std::size_t maxBody, Request* out, std::string* why)
{
    return BeastRequest::parse(bytes, maxBody, out, why);
}

void Intake::refuse(int status, const char* message)
{
    m_done = true;
    base::Json body;
    m_responder->sendJson(status, body.set("message", message).set("ok", false));
}

void Intake::feed(const char* data, std::size_t size)
{
    if (m_done)
    {
        return;
    }

    m_buf.append(data, size);

    if (m_buf.size() > m_opt.maxRequest)
    {
        return refuse(413, "request too large");
    }

    // The head is read once it is whole, and the body once that is: reading all of it again with every piece would cost its square.
    if (m_buf.size() < m_whole)
    {
        return;
    }

    if (m_whole == 0)
    {
        const std::size_t end = m_buf.find("\r\n\r\n", m_searched);

        if (end == std::string::npos && m_buf.size() > kMaxHead)
        {
            return refuse(413, "request too large");
        }

        m_searched = m_buf.size() < 3 ? 0 : m_buf.size() - 3;
        m_whole = end == std::string::npos ? 0 : end + 4;
    }

    Request r;

    std::size_t body = 0;
    switch (BeastRequest::parse(m_buf, m_opt.maxRequest, &r, nullptr, &body))
    {
    case RequestParser::State::Incomplete:
        m_whole += m_whole > 0 ? body : 0;
        return;
    case RequestParser::State::Bad:
        return refuse(400, "bad request");
    case RequestParser::State::TooLarge:
        return refuse(413, "request too large");
    case RequestParser::State::Complete:
        break;
    }

    m_done = true;
    m_buf.clear();
    r.peer = m_peer;
    r.client = m_opt.proxies.client(m_peer, r.header("x-forwarded-for"));
    r.openBefore = m_opt.proxies.contains(m_peer) && base::Text::lower(r.header("x-forwarded-proto")) == "http";
    m_handler(m_responder, r);
}

struct HttpServer::Impl
{
    std::unique_ptr<Transport> transport;
};

HttpServer::HttpServer(Options o, Handler h)
    : m_opt(std::move(o)),
      m_handler(std::move(h)),
      m(std::make_unique<Impl>())
{}

HttpServer::~HttpServer() = default; // the transport stops (and joins its thread) before the handler goes

std::uint16_t HttpServer::port() const
{
    return m->transport ? m->transport->port() : 0;
}

bool HttpServer::start(std::string* err)
{
    m->transport = m_opt.transport ? m_opt.transport(m_opt, m_handler) : AsioTransport::make(m_opt, m_handler);

    if (m->transport->start(err))
    {
        return true;
    }

    m->transport.reset();
    return false;
}

std::string HttpServer::reasonPhrase(int status)
{
    switch (status)
    {
    case 200:
        return "OK";
    case 201:
        return "Created";
    case 202:
        return "Accepted";
    case 303:
        return "See Other";
    case 400:
        return "Bad Request";
    case 401:
        return "Unauthorized";
    case 403:
        return "Forbidden";
    case 404:
        return "Not Found";
    case 405:
        return "Method Not Allowed";
    case 409:
        return "Conflict";
    case 406:
        return "Not Acceptable";
    case 426:
        return "Upgrade Required";
    case 413:
        return "Payload Too Large";
    case 421:
        return "Misdirected Request";
    case 429:
        return "Too Many Requests";
    case 503:
        return "Service Unavailable";
    default:
        return status >= 500 ? "Internal Server Error" : "Error";
    }
}

std::optional<base::Json> HttpServer::parseObject(std::string_view body)
{
    auto j = base::Json::parse(body);

    if (!j || !j->isObject())
    {
        return std::nullopt;
    }

    return j;
}

bool HttpServer::bearerMatches(const Request& r, std::string_view token)
{
    if (token.empty())
    {
        return false;
    }

    const std::string want = "Bearer " + std::string(token), got = r.header("authorization");

    if (want.size() != got.size())
    {
        return false;
    }

    unsigned char diff = 0;

    for (std::size_t i = 0; i < want.size(); ++i)
    {
        diff |= static_cast<unsigned char>(want[i] ^ got[i]);
    }

    return diff == 0;
}

} // namespace updraft::http
