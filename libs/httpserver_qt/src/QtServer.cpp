#include "QtServer.h"

#include "QtConnection.h"
#include "SocketRef.h"
#include "updraft/httpserver/Intake.h"

#include <QByteArray>
#include <QFile>
#include <QHostAddress>
#include <QObject>
#include <QSslCertificate>
#include <QSslConfiguration>
#include <QSslKey>
#include <QSslServer>
#include <QString>
#include <QTcpServer>
#include <QTcpSocket>

#include <optional>

namespace updraft::http
{

bool QtServer::start(std::string* err)
{
    if (!makeServer(err))
    {
        return false;
    }

    const auto onPendingConnectionAvailable = [this]
    {
        acceptAll();
    };

    QObject::connect(m_server.get(), &QTcpServer::pendingConnectionAvailable, m_server.get(),
                     onPendingConnectionAvailable);

    if (m_server->listen(QHostAddress(QString::fromStdString(m_opt.bindAddress)), m_opt.port))
    {
        return true;
    }

    *err = m_server->errorString().toStdString();

    return false;
}

bool QtServer::makeServer(std::string* err)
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

void QtServer::acceptAll()
{
    while (QTcpSocket* socket = m_server->nextPendingConnection())
    {
        auto intake = std::make_shared<Intake>(
            m_opt, m_handler, std::make_shared<Responder>(std::make_shared<QtConnection>(SocketRef::track(socket))),
            peerOf(socket->peerAddress()));

        QObject::connect(socket, &QTcpSocket::disconnected, socket, &QObject::deleteLater);

        auto onReadyRead = [socket, intake]
        {
            const QByteArray chunk = socket->readAll();

            intake->feed(chunk.constData(), std::size_t(chunk.size()));
        };

        QObject::connect(socket, &QTcpSocket::readyRead, socket, std::move(onReadyRead));
    }
}

std::optional<QSslConfiguration> QtServer::tlsConfig(std::string* err) const
{
    QFile file(QString::fromStdString(m_opt.tlsCert));
    QFile currentFile(QString::fromStdString(m_opt.tlsKey));

    if (!file.open(QIODevice::ReadOnly) || !currentFile.open(QIODevice::ReadOnly))
    {
        *err = "cannot read the TLS certificate or key";

        return std::nullopt;
    }

    QSslConfiguration conf = QSslConfiguration::defaultConfiguration();
    const auto chain = QSslCertificate::fromData(file.readAll(), QSsl::Pem);

    if (chain.isEmpty())
    {
        *err = "no certificate in " + m_opt.tlsCert;

        return std::nullopt;
    }

    conf.setLocalCertificateChain(chain);

    const QByteArray keyPem = currentFile.readAll();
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

} // namespace updraft::http
