// +--------------------------------------------------------------------------------------------------+
// | File:        SocketRef.h                                                                         |
// | Description: The socket as other threads see it: cleared, under the lock, when Qt destroys it,   |
// |              so an answer from another thread never reaches a deleted socket.                    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <QMetaObject>
#include <QTcpSocket>

#include <atomic>
#include <memory>
#include <mutex>

namespace updraft::http
{

// The socket as other threads see it: cleared, under the lock, when Qt destroys it, so an answer from another thread
// never reaches a deleted socket. The answer itself runs on the socket's thread.
struct SocketRef
{
    std::mutex lock;
    QTcpSocket* socket = nullptr;
    std::atomic<bool> open{ true };

    static std::shared_ptr<SocketRef> track(QTcpSocket* s);

    template <class F>
    void onSocketThread(F f)
    {
        std::lock_guard guard(lock);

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

} // namespace updraft::http
