#include "updraft/agent/TerminalBroker.h"

#include "updraft/agent/ExternalInstaller.h"
#include "updraft/base/Platform.h"
#include "updraft/base/Url.h"

#include <algorithm>
#include <utility>

namespace updraft::agent {

using terminal::HostSession;

namespace {

// How a terminal can end: the outcome reported, and the words for the history.
struct Ending { const char *reason, *outcome, *words; };
const Ending kEndings[] = {
    {"exited", "applied", "the shell ended"},
    {"ended-by-viewer", "applied", "the operator closed it"},
    {"ended-here", "applied", "the agent stopped"},
    {"expired", "applied", "its time was up"},
    {"disconnected", "failed", "the connection was lost"},
    {"timeout", "failed", "the operator's console stopped answering"},
    {"no-viewer", "failed", "the operator's console never joined"},
    {"not-compared", "failed", "the operator did not confirm this machine's key"},
    {"start", "failed", "the shell could not be started"},
    {"tampered", "failed", "the connection was tampered with"},
    {"protocol", "failed", "the operator's console sent something invalid"},
};
const Ending &endingFor(const std::string &reason)
{
    static const Ending other{"failed", "failed", "something went wrong"};
    const auto it = std::find_if(std::begin(kEndings), std::end(kEndings), [&](const Ending &e) { return reason == e.reason; });
    return it == std::end(kEndings) ? other : *it;
}

} // namespace

TerminalBroker::TerminalBroker(io::Scheduler &scheduler, Options options, Host host)
    : m_scheduler(scheduler), m_opt(std::move(options)), m_host(std::move(host)) {}

TerminalBroker::~TerminalBroker()
{
    ++*m_turn;
    m_session.reset();
}

std::string TerminalBroker::start(const fleet::Command &c, const fleet::SignedBy &by)
{
    const std::string who = by.listed ? by.describe() : "\"" + c.operatorName + "\" (name not verified)";
    std::string why = refusal(c);
    if (why.empty()) why = open(c);
    if (!why.empty()) {
        m_host.log("warn", "terminal: " + who + " asked for one: refused (" + why + ")");
        return why;
    }
    m_id = c.id;
    m_who = who;
    return {};
}

// What the owner's settings allow. Nothing in a command can change them.
std::string TerminalBroker::refusal(const fleet::Command &c) const
{
    if (!m_opt.config.enabled) return "terminal-off";
    // One person with a shell can do anything the owner wants two people for, and change that rule too.
    if (!m_opt.commandKeys.cosigned().empty()) return "cosign";
    const auto relay = base::Url::parse(c.terminal.relay), server = base::Url::parse(m_opt.reportUrl);
    if (!relay || !server || server->host().empty() || relay->host() != server->host()) return "relay-host";
    if (m_session) return "busy";
    return m_opt.connect ? "" : "unsupported";
}

std::string TerminalBroker::open(const fleet::Command &c)
{
    using fleet::MachineKey;
    const fleet::TerminalGrant &g = c.terminal;
    const auto shell = terminal::Shell::find(m_opt.config.shell, nullptr);
    MachineKey key;
    if (!shell) return "no-shell";
    if (!key.load(m_opt.keyFile, nullptr)) return "key";
    HostSession::Options o = m_opt.session;
    o.session = g.session;
    o.viewerKey = g.viewerKey;
    o.machineId = m_opt.machineId;
    o.shell = *shell;
    o.environment = ExternalInstaller::cleanEnvironment(base::Platform::osName(base::Platform::currentOs()));
    o.longest = std::chrono::minutes(std::min(g.minutes, m_opt.config.maxMinutes));
    HostSession::Events e;
    const int turn = ++*m_turn;
    e.live = [this, turn] { later(turn, [this] { onLive(); }); };
    e.ended = [this, turn](const HostSession::Summary &s) { later(turn, [this, s] { onEnded(s); }); };
    m_session = std::make_unique<HostSession>(std::move(o), std::move(e));
    const std::string t = MachineKey::transcript(g.session, g.viewerKey, m_session->publicKey(), m_opt.machineId, MachineKey::Use::Terminal);
    m_session->start({key.publicKey(), key.sign(t)}, m_opt.connect(g.relay, g.session, fleet::RelayTicket::agent(m_opt.reportToken, g.session)));
    return {};
}

void TerminalBroker::later(int turn, std::function<void()> f)
{
    m_scheduler.post([now = m_turn, turn, f = std::move(f)] { if (*now == turn) f(); });
}

void TerminalBroker::onLive()
{
    m_host.log("info", "terminal: " + m_who + " opened one");
    m_host.notice(m_who + " opened a terminal on this computer");
}

// What was typed or shown is never part of this: only how much.
void TerminalBroker::onEnded(const HostSession::Summary &s)
{
    m_session.reset();
    const Ending &e = endingFor(s.reason);
    std::string detail = e.words;
    if (s.exitCode) detail += " with code " + std::to_string(*s.exitCode);
    if (s.started) detail += ", " + std::to_string(s.seconds) + " seconds, " + std::to_string(s.typed) + " bytes typed, " + std::to_string(s.printed) + " shown";
    m_host.log(std::string(e.outcome) == "applied" ? "info" : "warn", "terminal: " + m_who + ": " + (s.started ? "ended" : "did not start") + ", " + detail);
    if (s.started) m_host.notice("The terminal of " + m_who + " has ended");
    const std::string id = std::exchange(m_id, {});
    m_host.chunk(id, {1, "out", detail + "\n"});
    m_host.result(id, e.outcome, std::string(e.outcome) == "applied" && s.reason == "exited" ? "" : s.reason);
}

} // namespace updraft::agent
