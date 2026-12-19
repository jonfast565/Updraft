#include "updraft/httpserver/HttpServer.h"

#include "updraft/base/Url.h"

#include <QFile>
#include <QPointer>
#include <QSslCertificate>
#include <QSslConfiguration>
#include <QSslKey>
#include <QSslServer>
#include <QTcpServer>
#include <QTcpSocket>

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

struct Responder::Connection {
    QPointer<QTcpSocket> socket;
};

Responder::Responder(std::shared_ptr<Connection> c) : m_c(std::move(c)) {}
Responder::~Responder() = default;

bool Responder::connected() const
{
    return !m_answered && m_c->socket && m_c->socket->state() == QAbstractSocket::ConnectedState;
}

void Responder::send(int status, std::string_view body, const Headers &headers)
{
    if (!connected()) return;
    m_answered = true;
    std::string out = "HTTP/1.1 " + std::to_string(status) + ' ' + HttpServer::reasonPhrase(status) + "\r\n";
    for (const auto &[k, v] : headers) out += k + ": " + v + "\r\n";
    out += "Content-Length: " + std::to_string(body.size()) + "\r\nConnection: close\r\n\r\n";
    out += body;
    m_c->socket->write(out.data(), qint64(out.size()));
    m_c->socket->disconnectFromHost();
}

void Responder::sendJson(int status, const base::Json &body, Headers headers)
{
    headers.insert(headers.begin(), {"Content-Type", "application/json"});
    send(status, body.dump(), headers);
}

void Responder::abort()
{
    m_answered = true;
    if (m_c->socket) m_c->socket->abort();
}

struct HttpServer::Impl {
    std::unique_ptr<QTcpServer> server;
};

namespace {

class Parse {
public:
    // The request in `buf`, once it is complete; sets *status to 400/413 when it can never be one.
    static std::optional<Request> request(const std::string &buf, std::size_t max, int *status)
    {
        const std::size_t end = buf.find("\r\n\r\n");
        if (end == std::string::npos) return std::nullopt;
        Request r;
        std::vector<std::string_view> lines;
        const std::string_view head(buf.data(), end);
        for (std::size_t s = 0; s <= head.size();) {
            const std::size_t e = std::min(head.find('\n', s), head.size());
            lines.push_back(head.substr(s, e - s));
            s = e + 1;
        }
        if (!firstLine(trim(lines[0]), &r)) { *status = 400; return std::nullopt; }
        for (std::size_t i = 1; i < lines.size(); ++i) {
            const std::size_t c = lines[i].find(':');
            if (c != std::string_view::npos && c > 0) r.headers[lower(trim(lines[i].substr(0, c)))] = std::string(trim(lines[i].substr(c + 1)));
        }
        const std::string len = r.header("content-length");
        char *stop = nullptr;
        const long long length = len.empty() ? 0 : std::strtoll(len.c_str(), &stop, 10);
        if ((!len.empty() && *stop != '\0') || length < 0 || std::size_t(length) > max) { *status = 413; return std::nullopt; }
        if (buf.size() < end + 4 + std::size_t(length)) return std::nullopt;   // wait for the rest of the body
        r.body = buf.substr(end + 4, std::size_t(length));
        return r;
    }

private:
    static bool firstLine(std::string_view line, Request *r)
    {
        const std::size_t sp1 = line.find(' ');
        if (sp1 == std::string_view::npos) return false;
        const std::size_t sp2 = line.find(' ', sp1 + 1);
        r->method = std::string(line.substr(0, sp1));
        const std::string_view target = line.substr(sp1 + 1, sp2 == std::string_view::npos ? std::string_view::npos : sp2 - sp1 - 1);
        const std::size_t q = target.find('?');
        r->path = base::Url::percentDecode(target.substr(0, q));
        if (q != std::string_view::npos) r->query = Query::parse(target.substr(q + 1));
        return true;
    }
    static std::string_view trim(std::string_view s)
    {
        while (!s.empty() && std::isspace(static_cast<unsigned char>(s.front()))) s.remove_prefix(1);
        while (!s.empty() && std::isspace(static_cast<unsigned char>(s.back()))) s.remove_suffix(1);
        return s;
    }
    static std::string lower(std::string_view s)
    {
        std::string out(s);
        for (char &c : out) c = char(std::tolower(static_cast<unsigned char>(c)));
        return out;
    }
};

std::optional<QSslConfiguration> tlsConfig(const HttpServer::Options &o, std::string *err)
{
    QFile c(QString::fromStdString(o.tlsCert)), k(QString::fromStdString(o.tlsKey));
    if (!c.open(QIODevice::ReadOnly) || !k.open(QIODevice::ReadOnly)) { *err = "cannot read the TLS certificate or key"; return std::nullopt; }
    QSslConfiguration conf = QSslConfiguration::defaultConfiguration();
    const auto chain = QSslCertificate::fromData(c.readAll(), QSsl::Pem);
    if (chain.isEmpty()) { *err = "no certificate in " + o.tlsCert; return std::nullopt; }
    conf.setLocalCertificateChain(chain);
    const QByteArray keyPem = k.readAll();
    QSslKey key(keyPem, QSsl::Rsa, QSsl::Pem);
    if (key.isNull()) key = QSslKey(keyPem, QSsl::Ec, QSsl::Pem);
    if (key.isNull()) { *err = "cannot read the private key " + o.tlsKey + " (RSA or EC, PEM)"; return std::nullopt; }
    conf.setPrivateKey(key);
    return conf;
}

} // namespace

HttpServer::HttpServer(Options o, Handler h) : m_opt(std::move(o)), m_handler(std::move(h)), m(std::make_unique<Impl>()) {}
HttpServer::~HttpServer() = default;

std::uint16_t HttpServer::port() const { return m->server ? m->server->serverPort() : 0; }

bool HttpServer::start(std::string *err)
{
    if (!m_opt.tlsCert.empty()) {
        const auto conf = tlsConfig(m_opt, err);
        if (!conf) return false;
        auto ssl = std::make_unique<QSslServer>();
        ssl->setSslConfiguration(*conf);
        m->server = std::move(ssl);
    } else {
        m->server = std::make_unique<QTcpServer>();
    }
    QTcpServer *server = m->server.get();
    QObject::connect(server, &QTcpServer::pendingConnectionAvailable, server, [this, server] {
        while (QTcpSocket *s = server->nextPendingConnection()) {
            auto buf = std::make_shared<std::string>();
            auto done = std::make_shared<bool>(false);
            auto conn = std::make_shared<Responder::Connection>();
            conn->socket = s;
            auto responder = std::make_shared<Responder>(conn);
            QObject::connect(s, &QTcpSocket::disconnected, s, &QObject::deleteLater);
            QObject::connect(s, &QTcpSocket::readyRead, s, [this, s, buf, done, responder] {
                const QByteArray chunk = s->readAll();
                if (*done) return;
                buf->append(chunk.constData(), std::size_t(chunk.size()));
                const auto refuse = [&](int status, const char *message) {
                    *done = true;
                    base::Json body;
                    responder->sendJson(status, body.set("message", message).set("ok", false));
                };
                if (buf->size() > m_opt.maxRequest) return refuse(413, "request too large");
                int status = 0;
                const auto r = Parse::request(*buf, m_opt.maxRequest, &status);
                if (status == 400) return refuse(400, "bad request");
                if (status == 413) return refuse(413, "request too large");
                if (!r) return;
                buf->clear();
                *done = true;
                m_handler(responder, *r);
            });
        }
    });
    if (!server->listen(QHostAddress(QString::fromStdString(m_opt.bindAddress)), m_opt.port)) {
        *err = server->errorString().toStdString();
        return false;
    }
    return true;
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
