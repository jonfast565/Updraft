#include "updraft/ui/SingleInstance.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QLocalSocket>

namespace updraft::ui
{

SingleInstance::SingleInstance(QString name, QObject* parent)
    : QObject(parent),
      m_name(std::move(name))
{
    connect(&m_server, &QLocalServer::newConnection, this, &SingleInstance::onConnection);
}

// The user name is hashed: on Windows the endpoint is a named pipe that every session can list.
QString SingleInstance::defaultName()
{
    QString user = qEnvironmentVariable("USERNAME");

    if (user.isEmpty())
    {
        user = qEnvironmentVariable("USER");
    }

    const QByteArray hash = QCryptographicHash::hash(user.toUtf8(), QCryptographicHash::Sha256).toHex().left(16);

    return QCoreApplication::applicationName().toLower() + "-ui-" + QString::fromLatin1(hash);
}

bool SingleInstance::claim()
{
    QLocalSocket probe;

    probe.connectToServer(m_name);

    if (probe.waitForConnected(kConnectMs))
    {
        probe.write("show\n");
        probe.waitForBytesWritten(kConnectMs);
        probe.disconnectFromServer();
        return false;
    }

    QLocalServer::removeServer(m_name); // a stale endpoint left by an instance that crashed (POSIX sockets)
    m_server.setSocketOptions(QLocalServer::UserAccessOption);
    return m_server.listen(m_name);
}

void SingleInstance::onConnection()
{
    // A connection is the request: only another instance connects, and only to ask for the window. Waiting for its
    // "show" line raced on Windows, where a pipe client that writes and closes at once can be gone before it is read.
    while (QLocalSocket* socket = m_server.nextPendingConnection())
    {
        socket->deleteLater();
        emit showRequested();
    }
}

} // namespace updraft::ui
