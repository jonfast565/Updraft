#include "updraft/httpserver_qt/QtTransport.h"
#include "updraft/httpserver/Transport.h"

#include <algorithm>
#include <QFile>
#include <QSslCertificate>
#include <QSslConfiguration>
#include <QSslKey>
#include <QSslServer>
#include <QTcpServer>
#include <QTcpSocket>

#include <atomic>
#include <mutex>
#include <optional>

namespace updraft::http
{

namespace
{

// The socket as other threads see it: cleared, under the lock, when Qt destroys it, so an answer from another thread
// never reaches a deleted socket. The answer itself runs on the socket's thread.
struct SocketRef
{
    std::mutex lock;
    QTcpSocket* socket = nullptr;
    std::atomic<bool> open{ true };

    static std::shared_ptr<SocketRef> track(QTcpSocket* s)
    {
        auto ref = std::make_shared<SocketRef>();
        ref->socket = s;
        QObject::connect(s, &QTcpSocket::disconnected,
                         [ref]
                         {
                             ref->open = false;
                         });
        QObject::connect(s, &QObject::destroyed,
                         [ref]
                         {
                             std::lock_guard g(ref->lock);
                             ref->socket = nullptr;
                             ref->open = false;
                         });
        return ref;
    }

    template <class F>
    void onSocketThread(F f)
    {
        std::lock_guard g(lock);

        if (socket)
        {
            QMetaObject::invokeMethod(socket,
                                      [s = socket, f = std::move(f)]
                                      {
                                          f(s);
                                      });
        }
    }
};

class QtConnection final : public Responder::Connection
{
public:
    explicit QtConnection(std::shared_ptr<SocketRef> ref)
        : m_ref(std::move(ref))
    {}

    void write(std::string bytes) override
    {
        m_ref->onSocketThread(
            [b = std::move(bytes)](QTcpSocket* s)
            {
                s->write(b.data(), qint64(b.size()));
                s->disconnectFromHost();
            });
    }

    void abort() override
    {
        m_ref->onSocketThread(
            [](QTcpSocket* s)
            {
                s->abort();
            });
    }

    bool open() const override { return m_ref->open; }

private:
    std::shared_ptr<SocketRef> m_ref;
};

class QtServer final : public Transport
{
public:
    QtServer(const HttpServer::Options& o, const HttpServer::Handler& h)
        : m_opt(o),
          m_handler(h)
    {}

    bool start(std::string* err) override
    {
        if (!makeServer(err))
        {
            return false;
        }

        QObject::connect(m_server.get(), &QTcpServer::pendingConnectionAvailable, m_server.get(),
                         [this]
                         {
                             acceptAll();
                         });

        if (m_server->listen(QHostAddress(QString::fromStdString(m_opt.bindAddress)), m_opt.port))
        {
            return true;
        }

        *err = m_server->errorString().toStdString();
        return false;
    }

    std::uint16_t port() const override { return m_server ? m_server->serverPort() : 0; }

private:
    bool makeServer(std::string* err)
    {
        if (m_opt.tlsCert.empty())
        {
            m_server = std::make_unique<QTcpServer>();
            return true;
        }

        const auto conf = tlsConfig(err);

        if (!conf)
        {
            return false;
        }

        auto ssl = std::make_unique<QSslServer>();
        ssl->setSslConfiguration(*conf);
        m_server = std::move(ssl);
        return true;
    }

    static Peer peerOf(const QHostAddress& a)
    {
        const Q_IPV6ADDR six = a.toIPv6Address(); // an IPv4 address comes mapped
        unsigned char bytes[16];
        std::copy(six.c, six.c + 16, bytes);
        return Peer::v6(bytes);
    }

    void acceptAll()
    {
        while (QTcpSocket* s = m_server->nextPendingConnection())
        {
            auto intake = std::make_shared<Intake>(
                m_opt, m_handler, std::make_shared<Responder>(std::make_shared<QtConnection>(SocketRef::track(s))),
                peerOf(s->peerAddress()));
            QObject::connect(s, &QTcpSocket::disconnected, s, &QObject::deleteLater);
            QObject::connect(s, &QTcpSocket::readyRead, s,
                             [s, intake]
                             {
                                 const QByteArray chunk = s->readAll();
                                 intake->feed(chunk.constData(), std::size_t(chunk.size()));
                             });
        }
    }

    std::optional<QSslConfiguration> tlsConfig(std::string* err) const
    {
        QFile c(QString::fromStdString(m_opt.tlsCert)), k(QString::fromStdString(m_opt.tlsKey));

        if (!c.open(QIODevice::ReadOnly) || !k.open(QIODevice::ReadOnly))
        {
            *err = "cannot read the TLS certificate or key";
            return std::nullopt;
        }

        QSslConfiguration conf = QSslConfiguration::defaultConfiguration();
        const auto chain = QSslCertificate::fromData(c.readAll(), QSsl::Pem);

        if (chain.isEmpty())
        {
            *err = "no certificate in " + m_opt.tlsCert;
            return std::nullopt;
        }

        conf.setLocalCertificateChain(chain);
        const QByteArray keyPem = k.readAll();
        QSslKey key(keyPem, QSsl::Rsa, QSsl::Pem);

        if (key.isNull())
        {
            key = QSslKey(keyPem, QSsl::Ec, QSsl::Pem);
        }

        if (key.isNull())
        {
            *err = "cannot read the private key " + m_opt.tlsKey + " (RSA or EC, PEM)";
            return std::nullopt;
        }

        conf.setPrivateKey(key);
        return conf;
    }

    const HttpServer::Options& m_opt;
    const HttpServer::Handler& m_handler;
    std::unique_ptr<QTcpServer> m_server;
};

} // namespace

HttpServer::TransportFactory QtTransport::factory()
{
    return [](const HttpServer::Options& o, const HttpServer::Handler& h) -> std::unique_ptr<Transport>
    {
        return std::make_unique<QtServer>(o, h);
    };
}

} // namespace updraft::http
