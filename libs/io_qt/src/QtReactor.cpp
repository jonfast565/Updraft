#include "updraft/io/QtReactor.h"

#include <QSocketNotifier>
#include <QTimer>

#ifdef Q_OS_WIN
#include <winsock2.h>
#endif

namespace updraft::io
{

// One descriptor: a read and a write notifier. Notifiers are deleted later, never inside their own signal.
// On Windows a connection that fails (refused, unreachable) makes no notifier fire: select() reports it in the
// exception set, so while a write is wanted a timer asks select() for that.
struct QtReactor::Watch
{
    template <class T>
    using Later = std::unique_ptr<T, void (*)(T*)>;
    FdCallback cb;
    Later<QSocketNotifier> read
    {
        nullptr,
        [](QSocketNotifier* n)
        {
        n->deleteLater();
        }
    };
    Later<QSocketNotifier> write
    {
        nullptr,
        [](QSocketNotifier* n)
        {
        n->deleteLater();
        }
    };
    Later<QTimer> failed
    {
        nullptr,
        [](QTimer* t)
        {
        t->deleteLater();
        }
    };

    void set(int events)
    {
        read->setEnabled(events & Read);
        write->setEnabled(events & Write);

        if (!failed)
        {
            return;
        }

        if (events & Write)
        {
            failed->start();
        }
        else
        {
            failed->stop();
        }
    }
#ifdef Q_OS_WIN
    static bool connectFailed(int fd)
    {
        fd_set except;

        FD_ZERO(&except);
        FD_SET(SOCKET(fd), &except);

        timeval now{ 0, 0 };

        return select(0, nullptr, nullptr, &except, &now) == 1;
    }
#endif
};

QtReactor::QtReactor() = default;

QtReactor::~QtReactor() = default;

Reactor::Id QtReactor::watch(int fd, int events, FdCallback cb)
{
    const Id id = m_next++;
    auto watch = std::make_unique<Watch>();
    watch->cb = std::move(cb);

    watch->read.reset(new QSocketNotifier(qintptr(fd), QSocketNotifier::Read));
    watch->write.reset(new QSocketNotifier(qintptr(fd), QSocketNotifier::Write));

    // the callback may unwatch (or watch again): look the watch up by id each time instead of capturing it
    const auto fire = [this, id](int ready)
    {
        const auto it = m_watches.find(id);
        if (it != m_watches.end())
        {
            const FdCallback cb = it->second->cb;

            cb(ready);
        }
    };

    auto onActivated = [fire]
    {
        fire(Read);
    };

    QObject::connect(watch->read.get(), &QSocketNotifier::activated, std::move(onActivated));

    auto why = [fire]
    {
        fire(Write);
    };

    QObject::connect(watch->write.get(), &QSocketNotifier::activated, std::move(why));
#ifdef Q_OS_WIN
    watch->failed.reset(new QTimer);
    watch->failed->setInterval(100);

    auto onTimeout = [fire, fd]
    {
        if (Watch::connectFailed(fd))
        {
            fire(Read | Write); // the owner reads the error
        }
    };

    QObject::connect(watch->failed.get(), &QTimer::timeout, std::move(onTimeout));
#endif
    watch->set(events);
    m_watches.emplace(id, std::move(watch));
    return id;
}

void QtReactor::modify(Id watcher, int events)
{
    if (const auto it = m_watches.find(watcher); it != m_watches.end())
    {
        it->second->set(events);
    }
}

void QtReactor::unwatch(Id watcher)
{
    const auto it = m_watches.find(watcher);

    if (it == m_watches.end())
    {
        return;
    }

    it->second->set(0);
    m_watches.erase(it);
}

} // namespace updraft::io
