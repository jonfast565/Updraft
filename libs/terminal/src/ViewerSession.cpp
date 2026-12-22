#include "updraft/terminal/ViewerSession.h"

#include "updraft/base/Crypto.h"
#include "updraft/fleet/DesktopGrant.h"

#include <algorithm>
#include <utility>

namespace updraft::terminal {

using std::chrono::milliseconds;
using sealed::Handshake;
using sealed::Link;
using M = Messages;

ViewerSession::ViewerSession(std::unique_ptr<Link> link, Options options, Events events)
    : m_link(std::move(link)), m_opt(std::move(options)), m_events(std::move(events)) {}

ViewerSession::~ViewerSession()
{
    m_silent = true;
    end();
    if (m_thread.joinable()) m_thread.join();
}

void ViewerSession::start()
{
    m_thread = std::thread([this] { run(); });
}

void ViewerSession::stop(const std::string &reason)
{
    {
        const std::lock_guard lock(m_lock);
        if (m_reason.empty()) m_reason = reason;
    }
    m_wake.notify_all();
}

void ViewerSession::run()
{
    Link::Events e;
    e.received = [this](const std::string &m) { received(m); };
    e.closed = [this](const std::string &reason) { stop(reason.empty() ? "disconnected" : reason); };
    m_link->open(std::move(e));
    std::unique_lock lock(m_lock);
    while (m_reason.empty()) {
        m_wake.wait_for(lock, milliseconds(250), [this] { return !m_reason.empty(); });
        const auto now = Clock::now();
        if (!m_reason.empty() || !m_answered) continue;
        if (now - m_heard > m_opt.quietEnd) m_reason = "timeout";
        if (now - m_pinged < milliseconds(1000)) continue;
        m_pinged = now;
        lock.unlock();
        post(M::Ping{micros()});
        lock.lock();
    }
    const std::string reason = m_reason;
    const auto code = m_exitCode;
    lock.unlock();
    if (reason == "ended-by-viewer") post(M::Bye{reason});
    m_link->close();
    if (m_events.ended && !m_silent) m_events.ended(reason, code);
}

void ViewerSession::confirm()
{
    M::Ready r;
    {
        const std::lock_guard lock(m_lock);
        if (!m_answered || m_ready || !m_reason.empty()) return;
        m_ready = true;
        r = {m_opt.cols, m_opt.rows};
    }
    post(r);
}

bool ViewerSession::input(std::string_view data)
{
    {
        const std::lock_guard lock(m_lock);
        if (!m_live || !m_reason.empty() || m_pending.size() + data.size() > kMaxPending) return false;
        m_pending.append(data);
    }
    pump();
    return true;
}

void ViewerSession::pump()
{
    const std::lock_guard order(m_pumpLock);
    for (;;) {
        M::Input next;
        {
            const std::lock_guard lock(m_lock);
            const std::uint64_t room = M::kWindow - (m_sent - m_acked);
            next.data = m_pending.substr(0, std::size_t(std::min<std::uint64_t>(room, M::kChunk)));
            if (next.data.empty()) return;
            m_pending.erase(0, next.data.size());
            m_sent += next.data.size();
        }
        post(next);
    }
}

void ViewerSession::resize(int cols, int rows)
{
    if (!Wire::validSize(cols, rows)) return;
    {
        const std::lock_guard lock(m_lock);
        m_opt.cols = cols;
        m_opt.rows = rows;
        if (!m_ready) return;   // Ready will say it
    }
    post(M::Resize{cols, rows});
}

void ViewerSession::consumed(std::size_t bytes)
{
    const std::lock_guard inOrder(m_ackLock);   // a total that goes back ends the session at the other side
    M::Ack a;
    {
        const std::lock_guard lock(m_lock);
        m_consumed = std::min(m_consumed + bytes, m_received);
        a.total = m_consumed;
    }
    post(a);
}

std::string ViewerSession::changedKey() const
{
    const std::lock_guard lock(m_lock);
    return m_changedKey;
}

void ViewerSession::post(const Wire::Any &m)
{
    const std::string plain = Wire::encode(m);
    const std::lock_guard lock(m_sendLock);
    if (m_secure) m_link->send(m_secure->channel.seal(plain));
}

// ---------- the link's thread ----------

void ViewerSession::received(const std::string &message)
{
    std::optional<std::string> plain;
    {
        std::unique_lock lock(m_sendLock);
        if (!m_secure) {
            lock.unlock();
            return hello(message);
        }
        plain = m_secure->channel.open(message);
    }
    if (!plain) return stop("tampered");
    const auto m = Wire::decode(*plain);
    if (!m) return stop("protocol");
    {
        const std::lock_guard lock(m_lock);
        if (!m_reason.empty()) return;
        m_heard = Clock::now();
    }
    std::visit([this](const auto &x) { on(x); }, *m);
}

// Nothing the other side says counts until its signature ties this session's keys to the machine's own key.
void ViewerSession::hello(const std::string &message)
{
    using fleet::MachineKey;
    const auto h = Handshake::decode(message);
    if (!h) return stop("protocol");
    const std::string t = MachineKey::transcript(m_opt.session, m_opt.keys.publicKey, h->hostKey, m_opt.machineId, MachineKey::Use::Terminal);
    if (!base::Crypto::verify(t, h->signature, h->machineKey)) return stop("not-the-machine");
    const bool known = h->machineKey == m_opt.pinnedKey;
    if (!known && !m_opt.pinnedKey.empty()) {
        {
            const std::lock_guard lock(m_lock);
            m_changedKey = h->machineKey;
        }
        return stop("key-changed");
    }
    auto keys = Handshake::viewer(m_opt.keys, h->hostKey, t);
    if (!keys) return stop("protocol");
    const std::string code = keys->code;
    {
        const std::lock_guard lock(m_sendLock);
        m_secure = std::move(keys);
    }
    {
        const std::lock_guard lock(m_lock);
        m_answered = true;
        m_heard = Clock::now();
    }
    if (m_events.answered) m_events.answered(h->machineKey, code, known);
    if (known) confirm();
}

void ViewerSession::on(const M::Welcome &m)
{
    {
        const std::lock_guard lock(m_lock);
        if (!m_ready || m_live) { m_reason = "protocol"; m_wake.notify_all(); return; }
        m_live = true;
    }
    if (m_events.welcome) m_events.welcome(m);
}

void ViewerSession::on(const M::Output &m)
{
    {
        const std::lock_guard lock(m_lock);
        m_received += m.data.size();
        if (!m_live || m_received - m_consumed > M::kWindow) { m_reason = "protocol"; m_wake.notify_all(); return; }
    }
    if (m_events.output) m_events.output(m.data);
}

void ViewerSession::on(const M::Ack &m)
{
    {
        const std::lock_guard lock(m_lock);
        if (m.total < m_acked || m.total > m_sent) { m_reason = "protocol"; m_wake.notify_all(); return; }
        m_acked = m.total;
    }
    pump();
}

void ViewerSession::on(const M::Pong &m) { m_roundTrip = double(micros() - std::min(m.stamp, micros())) / 1000; }

void ViewerSession::on(const M::Exit &m)
{
    const std::lock_guard lock(m_lock);
    m_exitCode = m.code;
}

} // namespace updraft::terminal
