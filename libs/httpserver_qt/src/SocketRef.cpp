#include "SocketRef.h"

#include <QObject>
#include <QTcpSocket>

#include <memory>
#include <mutex>

namespace updraft::http
{

std::shared_ptr<SocketRef> SocketRef::track(QTcpSocket* s)
{
    auto ref = std::make_shared<SocketRef>();
    ref->socket = s;

    auto onDisconnected = [ref]
    {
        ref->open = false;
    };

    QObject::connect(s, &QTcpSocket::disconnected, std::move(onDisconnected));

    auto onDestroyed = [ref]
    {
        std::lock_guard guard(ref->lock);

        ref->socket = nullptr;
        ref->open = false;
    };

    QObject::connect(s, &QObject::destroyed, std::move(onDestroyed));
    return ref;
}

} // namespace updraft::http
