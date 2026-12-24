#include "updraft/terminal/HostSession.h"

#include "updraft/fleet/DesktopGrant.h"

#include <algorithm>
#include <utility>

namespace updraft::terminal {

using std::chrono::milliseconds;
using sealed::Handshake;
using sealed::Link;
using M = Messages;

HostSession::HostSession(Options options, Events events)
    : m_opt(std::move(options)), m_events(std::move(events)), m_keys(Handshake::KeyPair::make())
{
    using fleet::SessionProof;
    m_secure = Handshake::host(m_keys, m_opt.viewerKey, SessionProof::text(m_opt.session, m_opt.viewerKey, m_keys.publicKey, m_opt.machineId, SessionProof::Use::Terminal));
}

HostSession::~HostSession()
{
    m_silent = true;
    end("ended-here");
    if (m_thread.joinable()) m_thread.join();
}

void HostSession::start(Identity identity, std::unique_ptr<Link> link)
{
    m_identity = std::move(identity);
    m_link = std::move(link);
    m_began = Clock::now();
    m_thread = std::thread([this] { run(); });
}

void HostSession::end(const std::string &reason)
{
    {
        const std::lock_guard lock(m_lock);
        if (!m_reason.empty()) return;
        m_reason = reason;
        if (m_pty) m_pty->hangUp();   // under the lock: the shell is taken down in finish(), never on the caller's thread
    }
    m_wake.notify_all();
}

void HostSession::run()
{
    if (!m_secure) end("protocol");
    Link::Events e;
    e.opened = [this] { m_link->send(Handshake::encode({m_keys.publicKey, m_identity.machineKey, m_identity.signature})); };
    e.received = [this](const std::string &m) { received(m); };
    e.closed = [this](const std::string &) { end("disconnected"); };
    m_link->open(std::move(e));
    while (wait()) startShell();
    finish();
}

// True when there is a shell to start.
bool HostSession::wait()
{
    std::unique_lock lock(m_lock);
    for (;;) {
        m_wake.wait_for(lock, milliseconds(200), [this] { return !m_reason.empty() || m_starting; });
        if (!m_reason.empty()) return false;
        if (std::exchange(m_starting, false)) return true;
        const std::string why = overdue(Clock::now());
        if (why.empty()) continue;
        lock.unlock();
        end(why);
        return false;
    }
}

std::string HostSession::overdue(Clock::time_point now) const
{
    if (m_joined == Clock::time_point{}) return now - m_began > m_opt.joinWithin ? "no-viewer" : "";
    if (now - m_heard > m_opt.quietEnd) return "timeout";
    if (m_live == Clock::time_point{}) return now - m_joined > m_opt.compareWithin ? "not-compared" : "";
    return now - m_live > m_opt.longest ? "expired" : "";
}

void HostSession::startShell()
{
    Pty::Options o;
    o.program = m_opt.shell.program;
    o.args = m_opt.shell.args;
    o.environment = m_opt.shell.environment(m_opt.environment);
    o.workingDir = m_opt.shell.home;
    {
        const std::lock_guard lock(m_lock);
        o.cols = m_ready->cols;
        o.rows = m_ready->rows;
    }
    std::string why;
    std::shared_ptr<Pty> pty = Pty::start(o, &why);
    if (!pty) return end("start");
    {
        const std::lock_guard lock(m_lock);
        m_pty = pty;
        m_live = Clock::now();
        m_summary.started = true;
        if (m_ready->cols != o.cols || m_ready->rows != o.rows) pty->resize(m_ready->cols, m_ready->rows);
        if (!m_reason.empty()) pty->hangUp();   // it ended meanwhile
    }
    send(M::Welcome{std::uint32_t(m_opt.longest.count() / 1000), m_opt.shell.account, m_opt.shell.program});
    if (m_events.live) m_events.live();
    m_reader = std::thread([this] { readShell(); });
    m_writer = std::thread([this] { writeShell(); });
}

// Output is never left out: when the console is behind, the shell waits, as at any terminal.
void HostSession::readShell()
{
    std::string piece;
    bool over = false;
    for (;;) {
        std::size_t room = 0;
        {
            std::unique_lock lock(m_lock);
            m_wake.wait(lock, [this] { return !m_reason.empty() || m_sent - m_acked < M::kWindow; });
            if (!m_reason.empty()) break;
            room = std::size_t(std::min<std::uint64_t>(M::kChunk, M::kWindow - (m_sent - m_acked)));
        }
        if (!m_pty->read(&piece, room)) break;
        {
            const std::lock_guard lock(m_lock);
            m_sent += piece.size();
        }
        send(M::Output{piece});
    }
    {
        const std::lock_guard lock(m_lock);
        if (!m_reason.empty()) over = true;
    }
    if (over) {
        while (m_pty->read(&piece, M::kChunk)) {}   // to the end: a shell being closed may wait for its last words to be read
        return;
    }
    const std::optional<int> code = m_pty->exitCode();
    {
        const std::lock_guard lock(m_lock);
        m_summary.exitCode = code;
    }
    if (code) send(M::Exit{*code});
    end("exited");
}

void HostSession::writeShell()
{
    std::uint64_t done = 0;
    for (;;) {
        std::string piece;
        {
            std::unique_lock lock(m_lock);
            m_wake.wait(lock, [this] { return !m_reason.empty() || !m_input.empty(); });
            if (!m_reason.empty()) return;
            piece = m_input.substr(0, M::kChunk);
        }
        if (!m_pty->write(piece)) return;   // the reader sees the end
        done += piece.size();
        {
            const std::lock_guard lock(m_lock);
            m_input.erase(0, piece.size());
        }
        send(M::Ack{done});
    }
}

void HostSession::finish()
{
    m_wake.notify_all();
    if (m_reader.joinable()) m_reader.join();
    if (m_writer.joinable()) m_writer.join();
    Summary s;
    std::shared_ptr<Pty> pty;
    bool joined = false;
    {
        const std::lock_guard lock(m_lock);
        m_summary.reason = m_reason;
        if (m_summary.started) m_summary.seconds = int(std::chrono::duration_cast<std::chrono::seconds>(Clock::now() - m_live).count());
        m_summary.typed = m_received;
        m_summary.printed = m_sent;
        s = m_summary;
        pty = std::move(m_pty);
        joined = m_joined != Clock::time_point{};
    }
    pty.reset();   // the shell is gone before anyone is told so
    if (joined) send(M::Bye{s.reason});
    m_link->close();
    if (m_events.ended && !m_silent) m_events.ended(s);
}

// ---------- the link's thread ----------

void HostSession::received(const std::string &message)
{
    std::optional<std::string> plain;
    {
        const std::lock_guard lock(m_sendLock);
        plain = m_secure->channel.open(message);
    }
    if (!plain) return end("tampered");
    const auto m = Wire::decode(*plain);
    if (!m) return end("protocol");
    const bool early = std::holds_alternative<M::Ready>(*m) || std::holds_alternative<M::Ping>(*m) || std::holds_alternative<M::Bye>(*m);
    {
        const std::lock_guard lock(m_lock);
        if (!m_reason.empty()) return;
        m_heard = Clock::now();
        if (m_joined == Clock::time_point{}) m_joined = m_heard;
        if (!m_ready && !early) { m_reason = "protocol"; m_wake.notify_all(); return; }
    }
    std::visit([this](const auto &x) { on(x); }, *m);
}

void HostSession::on(const M::Ready &m)
{
    {
        const std::lock_guard lock(m_lock);
        if (!m_ready) {
            m_ready = m;
            m_starting = true;
            m_wake.notify_all();
            return;
        }
    }
    end("protocol");
}

void HostSession::on(const M::Resize &m)
{
    const std::lock_guard lock(m_lock);
    *m_ready = {m.cols, m.rows};
    if (m_pty) m_pty->resize(m.cols, m.rows);
}

void HostSession::on(const M::Input &m)
{
    {
        const std::lock_guard lock(m_lock);
        m_received += m.data.size();
        m_input += m.data;
        if (m_input.size() <= M::kWindow) { m_wake.notify_all(); return; }
    }
    end("protocol");   // more than it may have on its way
}

void HostSession::on(const M::Ack &m)
{
    {
        const std::lock_guard lock(m_lock);
        if (m.total >= m_acked && m.total <= m_sent) {
            m_acked = m.total;
            m_wake.notify_all();
            return;
        }
    }
    end("protocol");
}

void HostSession::send(const Wire::Any &m)
{
    const std::string plain = Wire::encode(m);
    const std::lock_guard lock(m_sendLock);
    m_link->send(m_secure->channel.seal(plain));
}

} // namespace updraft::terminal
