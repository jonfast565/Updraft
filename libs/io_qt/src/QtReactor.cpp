#include "updraft/io/QtReactor.h"

#include <QSocketNotifier>

namespace updraft::io {

// One descriptor: a read and a write notifier. Notifiers are deleted later, never inside their own signal.
struct QtReactor::Watch {
    FdCallback cb;
    std::unique_ptr<QSocketNotifier, void (*)(QSocketNotifier *)> read{nullptr, [](QSocketNotifier *n) { n->deleteLater(); }};
    std::unique_ptr<QSocketNotifier, void (*)(QSocketNotifier *)> write{nullptr, [](QSocketNotifier *n) { n->deleteLater(); }};

    void set(int events)
    {
        read->setEnabled(events & Read);
        write->setEnabled(events & Write);
    }
};

QtReactor::QtReactor() = default;

QtReactor::~QtReactor() = default;

Reactor::Id QtReactor::watch(int fd, int events, FdCallback cb)
{
    const Id id = m_next++;
    auto w = std::make_unique<Watch>();
    w->cb = std::move(cb);
    w->read.reset(new QSocketNotifier(qintptr(fd), QSocketNotifier::Read));
    w->write.reset(new QSocketNotifier(qintptr(fd), QSocketNotifier::Write));
    // the callback may unwatch (or watch again): look the watch up by id each time instead of capturing it
    const auto fire = [this, id](int ready) {
        const auto it = m_watches.find(id);
        if (it != m_watches.end()) { const FdCallback cb = it->second->cb; cb(ready); }
    };
    QObject::connect(w->read.get(), &QSocketNotifier::activated, [fire] { fire(Read); });
    QObject::connect(w->write.get(), &QSocketNotifier::activated, [fire] { fire(Write); });
    w->set(events);
    m_watches.emplace(id, std::move(w));
    return id;
}

void QtReactor::modify(Id watcher, int events)
{
    if (const auto it = m_watches.find(watcher); it != m_watches.end()) it->second->set(events);
}

void QtReactor::unwatch(Id watcher)
{
    const auto it = m_watches.find(watcher);
    if (it == m_watches.end()) return;
    it->second->set(0);
    m_watches.erase(it);
}

} // namespace updraft::io
