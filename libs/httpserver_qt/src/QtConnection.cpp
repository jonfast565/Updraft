#include "QtConnection.h"

#include <QTcpSocket>

#include <string>

namespace updraft::http
{

void QtConnection::write(std::string bytes)
{
    auto onSocketThread = [b = std::move(bytes)](QTcpSocket* s)
    {
        s->write(b.data(), qint64(b.size()));
        s->disconnectFromHost();
    };

    m_ref->onSocketThread(std::move(onSocketThread));
}

} // namespace updraft::http
