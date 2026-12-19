#include "updraft/httpserver/HttpServer.h"

#include "Transport.h"
#include "updraft/base/Url.h"

#include <algorithm>
#include <cctype>


namespace updraft::http {

Query Query::parse(std::string_view raw)
{
    Query q;
    std::size_t start = 0;
    while (start <= raw.size()) {
        const std::size_t end = std::min(raw.find('&', start), raw.size());
        const std::string_view item = raw.substr(start, end - start);
        if (!item.empty()) {
            const std::size_t eq = item.find('=');
            q.m_items.emplace_back(base::Url::percentDecode(item.substr(0, eq)),
                                   eq == std::string_view::npos ? std::string() : base::Url::percentDecode(item.substr(eq + 1)));
        }
        start = end + 1;
    }
    return q;
}

std::string Query::value(std::string_view name) const
{
    for (const auto &[k, v] : m_items)
        if (k == name) return v;
    return {};
}

bool Query::has(std::string_view name) const
{
    for (const auto &item : m_items)
        if (item.first == name) return true;
    return false;
}

std::string Request::header(const std::string &name) const
{
    const auto it = headers.find(name);
    return it == headers.end() ? std::string() : it->second;
}

Responder::Responder(std::shared_ptr<Connection> c) : m_c(std::move(c)) {}
Responder::~Responder() = default;

bool Responder::connected() const { return !m_answered && m_c->open(); }

void Responder::send(int status, std::string_view body, const Headers &headers)
{
    if (!m_c->open() || m_answered.exchange(true)) return;
    std::string out = "HTTP/1.1 " + std::to_string(status) + ' ' + HttpServer::reasonPhrase(status) + "\r\n";
    for (const auto &[k, v] : headers) out += k + ": " + v + "\r\n";
    out += "Content-Length: " + std::to_string(body.size()) + "\r\nConnection: close\r\n\r\n";
    out += body;
    m_c->write(std::move(out));
}

void Responder::sendJson(int status, const base::Json &body, Headers headers)
{
    headers.insert(headers.begin(), {"Content-Type", "application/json"});
    send(status, body.dump(), headers);
}

void Responder::abort()
{
    m_answered = true;
    m_c->abort();
}

std::string_view RequestParser::trim(std::string_view s)
{
    while (!s.empty() && (s.front() == ' ' || s.front() == '\t' || s.front() == '\r')) s.remove_prefix(1);
    while (!s.empty() && (s.back() == ' ' || s.back() == '\t' || s.back() == '\r')) s.remove_suffix(1);
    return s;
}

bool RequestParser::token(std::string_view s)
{
    static const std::string_view extra = "!#$%&'*+-.^_`|~";
    return !s.empty() && std::all_of(s.begin(), s.end(), [](char c) {
        return std::isalnum(static_cast<unsigned char>(c)) || extra.find(c) != std::string_view::npos;
    });
}

// METHOD SP target [SP HTTP-version]
bool RequestParser::requestLine(std::string_view line, Request *r)
{
    const std::size_t sp1 = line.find(' ');
    if (sp1 == std::string_view::npos || !token(line.substr(0, sp1))) return false;
    const std::size_t sp2 = line.find(' ', sp1 + 1);
    const std::string_view target = line.substr(sp1 + 1, sp2 == std::string_view::npos ? std::string_view::npos : sp2 - sp1 - 1);
    if (target.empty() || target.find_first_of(" \t") != std::string_view::npos) return false;
    if (sp2 != std::string_view::npos && line.substr(sp2 + 1).rfind("HTTP/", 0) != 0) return false;
    r->method = std::string(line.substr(0, sp1));
    const std::size_t q = target.find('?');
    r->path = base::Url::percentDecode(target.substr(0, q));
    if (q != std::string_view::npos) r->query = Query::parse(target.substr(q + 1));
    return true;
}

bool RequestParser::headerLine(std::string_view line, Request *r, int *contentLengths)
{
    const std::size_t c = line.find(':');
    if (c == std::string_view::npos || !token(line.substr(0, c))) return false;
    std::string name(line.substr(0, c));
    for (char &ch : name) ch = char(std::tolower(static_cast<unsigned char>(ch)));
    if (name == "content-length") ++*contentLengths;
    if (name == "transfer-encoding") return false;   // chunked bodies are not supported: refuse, never guess the length
    r->headers[name] = std::string(trim(line.substr(c + 1)));
    return true;
}

RequestParser::State RequestParser::parse(std::string_view bytes, std::size_t maxBody, Request *out, std::string *why)
{
    const auto bad = [why](const char *reason) { if (why) *why = reason; return State::Bad; };
    const std::size_t end = bytes.find("\r\n\r\n");
    if (end == std::string_view::npos) return State::Incomplete;
    Request r;
    const std::string_view head = bytes.substr(0, end);
    std::size_t start = 0;
    int lengths = 0;
    for (bool first = true; start <= head.size(); first = false) {
        const std::size_t e = std::min(head.find('\n', start), head.size());
        const std::string_view line = trim(head.substr(start, e - start));
        start = e + 1;
        if (first ? !requestLine(line, &r) : !headerLine(line, &r, &lengths)) return bad(first ? "bad request line" : "bad header line");
    }
    if (lengths > 1) return bad("more than one Content-Length");
    const std::string len = r.header("content-length");
    if (!std::all_of(len.begin(), len.end(), [](char c) { return c >= '0' && c <= '9'; }) || (lengths && len.empty())) return bad("bad Content-Length");
    if (len.size() > 18 || (!len.empty() && std::stoull(len) > maxBody)) {
        if (why) *why = "request too large";
        return State::TooLarge;
    }
    const std::size_t length = len.empty() ? 0 : std::size_t(std::stoull(len));
    if (bytes.size() < end + 4 + length) return State::Incomplete;
    r.body = std::string(bytes.substr(end + 4, length));
    *out = std::move(r);
    return State::Complete;
}

void Intake::refuse(int status, const char *message)
{
    m_done = true;
    base::Json body;
    m_responder->sendJson(status, body.set("message", message).set("ok", false));
}

void Intake::feed(const char *data, std::size_t size)
{
    if (m_done) return;
    m_buf.append(data, size);
    if (m_buf.size() > m_opt.maxRequest) return refuse(413, "request too large");
    Request r;
    switch (RequestParser::parse(m_buf, m_opt.maxRequest, &r)) {
    case RequestParser::State::Incomplete: return;
    case RequestParser::State::Bad: return refuse(400, "bad request");
    case RequestParser::State::TooLarge: return refuse(413, "request too large");
    case RequestParser::State::Complete: break;
    }
    m_done = true;
    m_buf.clear();
    m_handler(m_responder, r);
}

struct HttpServer::Impl {
    std::unique_ptr<Transport> transport;
};

HttpServer::HttpServer(Options o, Handler h) : m_opt(std::move(o)), m_handler(std::move(h)), m(std::make_unique<Impl>()) {}
HttpServer::~HttpServer() = default;   // the transport stops (and joins its thread) before the handler goes

std::uint16_t HttpServer::port() const { return m->transport ? m->transport->port() : 0; }

bool HttpServer::start(std::string *err)
{
    const bool qt = m_opt.qtTransport || !m_opt.tlsCert.empty();
    m->transport = qt ? QtTransport::make(m_opt, m_handler) : StdTransport::make(m_opt, m_handler);
    if (m->transport->start(err)) return true;
    m->transport.reset();
    return false;
}

std::string HttpServer::reasonPhrase(int status)
{
    switch (status) {
    case 200: return "OK";
    case 201: return "Created";
    case 202: return "Accepted";
    case 400: return "Bad Request";
    case 401: return "Unauthorized";
    case 404: return "Not Found";
    case 405: return "Method Not Allowed";
    case 413: return "Payload Too Large";
    case 429: return "Too Many Requests";
    default: return status >= 500 ? "Internal Server Error" : "Error";
    }
}

std::optional<base::Json> HttpServer::parseObject(std::string_view body)
{
    auto j = base::Json::parse(body);
    if (!j || !j->isObject()) return std::nullopt;
    return j;
}

bool HttpServer::bearerMatches(const Request &r, std::string_view token)
{
    if (token.empty()) return false;
    const std::string want = "Bearer " + std::string(token), got = r.header("authorization");
    if (want.size() != got.size()) return false;
    unsigned char diff = 0;
    for (std::size_t i = 0; i < want.size(); ++i) diff |= static_cast<unsigned char>(want[i] ^ got[i]);
    return diff == 0;
}

} // namespace updraft::http
