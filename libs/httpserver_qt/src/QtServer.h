// +--------------------------------------------------------------------------------------------------+
// | File:        QtServer.h                                                                          |
// | Description: The HTTP server on Qt's sockets, with TLS.                                          |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/httpserver/HttpServer.h"
#include "updraft/httpserver/Transport.h"

#include <QFile>
#include <QHostAddress>
#include <QSslCertificate>
#include <QSslConfiguration>
#include <QSslKey>
#include <QSslServer>
#include <QTcpServer>
#include <QTcpSocket>

#include <algorithm>
#include <optional>

namespace updraft::http
{

class QtServer final : public Transport
{
public:
    QtServer(const HttpServer::Options& o, const HttpServer::Handler& h)
        : m_opt(o),
          m_handler(h)
    {}

    bool start(std::string* err) override;

    std::uint16_t port() const override { return m_server ? m_server->serverPort() : 0; }

private:
    bool makeServer(std::string* err);

    static Peer peerOf(const QHostAddress& a)
    {
        const Q_IPV6ADDR six = a.toIPv6Address(); // an IPv4 address comes mapped
        unsigned char bytes[16];

        std::copy(six.c, six.c + 16, bytes);
        return Peer::v6(bytes);
    }

    void acceptAll();

    std::optional<QSslConfiguration> tlsConfig(std::string* err) const;

    const HttpServer::Options& m_opt;
    const HttpServer::Handler& m_handler;
    std::unique_ptr<QTcpServer> m_server;
};

} // namespace updraft::http
