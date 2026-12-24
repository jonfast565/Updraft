#include "updraft/agent/DeskBroker.h"

#include "updraft/base/Crypto.h"
#include "updraft/base/Url.h"

#include <algorithm>
#include <map>

namespace updraft::agent {

using base::Json;
using ipc::Reply;

namespace {

// How a session or macro can end, as the tray app says it: the outcome reported, and the words for the history.
struct Ending { const char *reason, *outcome, *words; };
const Ending kEndings[] = {
    {"done", "applied", "it finished"},
    {"ended-here", "applied", "someone at this machine ended it"},
    {"ended-by-viewer", "applied", "the viewer ended it"},
    {"expired", "applied", "its time was up"},
    {"locked", "applied", "the screen was locked"},
    {"interrupted", "applied", "someone used the mouse or keyboard"},
    {"disconnected", "failed", "the connection was lost"},
    {"timeout", "failed", "the viewer stopped answering"},
    {"no-viewer", "failed", "the viewer never joined"},
    {"tampered", "failed", "the connection was tampered with"},
    {"protocol", "failed", "the viewer sent something invalid"},
    {"no-permission", "refused", "the system did not allow it"},
    {"declined", "refused", "someone said no when the desktop asked"},
    {"no-interaction", "refused", "the desktop was not allowed to be controlled when it asked"},
    {"unsupported", "refused", "this desktop does not support it"},
    {"portal-closed", "applied", "the desktop ended the sharing"},
    {"input", "failed", "the system refused the input"},
    {"capture", "failed", "the screen could not be captured"},
};
const Ending &endingFor(const std::string &reason)
{
    static const Ending other{"failed", "failed", "something went wrong"};
    for (const Ending &e : kEndings) if (reason == e.reason) return e;
    return other;
}

std::int64_t count(const Json &p, const char *key) { return std::clamp<std::int64_t>(p[key].asInt(0), 0, 1000000000); }

std::string plural(std::int64_t n, const std::string &one) { return std::to_string(n) + " " + one + (n == 1 ? "" : "s"); }

} // namespace

std::string DeskBroker::Offer::what() const
{
    if (macro()) return "play the macro \"" + command.macro.name + "\"";
    return command.desktop.scope == fleet::DesktopGrant::Scope::Control ? "see and control this screen" : "see this screen";
}

std::string DeskBroker::Offer::who() const { return by.describe(); }

DeskBroker::DeskBroker(io::Scheduler &scheduler, Options options, Host host)
    : m_opt(std::move(options)), m_host(std::move(host)), m_timer(scheduler)
{
    m_timer.setRepeating(true);
    m_timer.setCallback([this] { tick(); });
}

std::string DeskBroker::start(const fleet::Command &c, const std::string &envelope, const fleet::SignedBy &by)
{
    Offer o;
    o.command = c;
    o.envelope = envelope;
    o.by = by;
    o.trust = m_host.trust(by);
    if (const std::string why = refusal(c); !why.empty()) {
        note("warn", o.who() + " asked to " + o.what() + ": refused (" + why + ")");
        return why;
    }
    const int asked = c.action == fleet::CommandAction::Macro ? m_opt.config.maxMinutes : c.desktop.minutes;
    o.minutes = std::min(asked, m_opt.config.maxMinutes);
    o.stageAt = m_host.clock();
    m_offer = std::move(o);
    m_timer.start(std::chrono::seconds(1));
    m_host.changed();
    return {};
}

std::string DeskBroker::refusal(const fleet::Command &c) const
{
    if (const std::string why = ownerRefusal(c); !why.empty()) return why;
    return m_offer ? "busy" : trayRefusal(c);
}

// What the owner's settings allow. Nothing in a command can change them.
std::string DeskBroker::ownerRefusal(const fleet::Command &c) const
{
    if (!m_opt.config.enabled) return "desktop-off";
    if (c.action == fleet::CommandAction::Macro) return m_opt.config.macros ? "" : "macros-off";
    if (c.desktop.scope == fleet::DesktopGrant::Scope::Control && !m_opt.config.control) return "control-off";
    return relayIsOurs(c.desktop.relay) ? "" : "relay-host";
}

std::string DeskBroker::trayRefusal(const fleet::Command &c) const
{
    if (!trayPresent()) return "no-tray";
    if (m_tray.state == "locked" || m_tray.state == "secure") return "locked";
    if (m_tray.state == "no-user") return "no-user";
    if (m_tray.state != "active") return "session-unknown";
    const bool macro = c.action == fleet::CommandAction::Macro;
    if (!macro && !m_tray.view.empty()) return "view-unsupported";
    const bool control = macro || c.desktop.scope == fleet::DesktopGrant::Scope::Control;
    return control && !m_tray.control.empty() ? "control-unsupported" : "";
}

bool DeskBroker::relayIsOurs(const std::string &relay) const
{
    const auto r = base::Url::parse(relay), s = base::Url::parse(m_opt.reportUrl);
    return r && s && !s->host().empty() && r->host() == s->host();
}

bool DeskBroker::trayPresent() const { return m_tray.seen != Clock::time_point{} && m_host.clock() - m_tray.seen < kTrayGone; }

// Once a second while something is offered or running.
void DeskBroker::tick()
{
    if (!m_offer) { m_timer.stop(); return; }
    const auto age = m_host.clock() - m_offer->stageAt;
    if (!trayPresent()) return finish("failed", "tray-gone", "the Updraft app went away");
    if (m_offer->stage == Stage::Offered && age > kAnswerWithin) return finish("refused", "no-answer", "nobody answered");
    // the tray app ends a session itself; this is for one that no longer does
    if (m_offer->stage != Stage::Offered && age > std::chrono::minutes(m_offer->minutes + 6)) finish("failed", "timeout", "it did not end in time");
}

void DeskBroker::finish(const std::string &outcome, const std::string &code, const std::string &detail)
{
    const Offer o = *m_offer;
    m_offer.reset();
    m_timer.stop();
    note(outcome == "applied" ? "info" : "warn", o.who() + ": " + (o.started ? "ended" : "did not start") + " (" + o.what() + ")" +
                                                     (detail.empty() ? "" : ", " + detail));
    m_host.chunk(o.command.id, {1, "out", (detail.empty() ? code : detail) + "\n"});
    m_host.result(o.command.id, outcome, code);
    m_host.changed();
}

void DeskBroker::note(const std::string &level, const std::string &text)
{
    m_host.log(level, "desktop: " + text);
    m_notices.push_back(text);
    if (m_notices.size() > 20) m_notices.erase(m_notices.begin());
    m_host.changed();
}

Reply DeskBroker::handle(const std::string &method, const Json &params)
{
    using Fn = Reply (DeskBroker::*)(const Json &);
    static const std::map<std::string, Fn> table{{"deskHello", &DeskBroker::hello}, {"deskAnswer", &DeskBroker::answer},
                                                 {"deskSign", &DeskBroker::sign}, {"deskStarted", &DeskBroker::started},
                                                 {"deskEnded", &DeskBroker::ended}};
    const auto it = table.find(method);
    return it == table.end() ? Reply::fail("unknown method '" + method + "'") : (this->*it->second)(params);
}

Json DeskBroker::offerJson() const
{
    const Offer &o = *m_offer;
    Json groups = Json::Array{};
    for (const std::string &g : m_opt.hostGroups) groups.push(g);
    return Json().set("trust", o.trust).set("id", o.command.id).set("stage", o.stage == Stage::Offered ? "offered" : "running").set("command", o.envelope)
        .set("machine", m_opt.machineId).set("host_groups", std::move(groups))
        .set("ask", m_opt.config.ask).set("minutes", o.minutes).set("fps", m_opt.config.maxFps).set("macros", m_opt.config.macros);
}

Reply DeskBroker::hello(const Json &p)
{
    m_tray = {m_host.clock(), p["state"].asString(), p["view"].asString(), p["control"].asString()};
    Json notices = Json::Array{};
    for (const std::string &n : m_notices) notices.push(n);
    m_notices.clear();
    Json r;
    r.set("notices", std::move(notices));
    if (m_offer) r.set("offer", offerJson());
    return Reply::ok(std::move(r));
}

Reply DeskBroker::answer(const Json &p)
{
    if (!current(p) || m_offer->stage != Stage::Offered) return Reply::fail("nothing is waiting for an answer");
    if (!p["allow"].asBool(false)) {
        const bool silent = p["why"].asString() == "no-answer";
        finish("refused", silent ? "no-answer" : "denied", silent ? "nobody answered" : "it was refused at this machine");
        return Reply::ok();
    }
    if (m_offer->command.expires <= m_host.now()) {
        finish("refused", "expired", "the request had expired");
        return Reply::fail("the request has expired");
    }
    m_offer->stage = Stage::Allowed;
    m_offer->stageAt = m_host.clock();
    return Reply::ok();
}

// Signs the handshake of the session the person allowed: once, and only for the keys this offer names.
Reply DeskBroker::sign(const Json &p)
{
    if (!current(p) || m_offer->stage != Stage::Allowed || m_offer->macro()) return Reply::fail("no session to sign");
    const auto hostKey = base::Crypto::fromBase64(p["key"].asString(), 32);
    if (!hostKey) return Reply::fail("key must be a base64 X25519 public key");
    const fleet::DesktopGrant &g = m_offer->command.desktop;
    const std::string signature = m_opt.identity ? m_opt.identity->sign(DocumentKind::Session, fleet::SessionProof::text(g.session, g.viewerKey, *hostKey, m_opt.machineId)) : std::string();
    if (signature.empty()) return Reply::fail("this machine has not joined its fleet");
    m_offer->stage = Stage::Signed;
    return Reply::ok(Json().set("machine", m_opt.machineId).set("machine_key", base::Crypto::toBase64(m_opt.identity->key()))
        .set("signature", base::Crypto::toBase64(signature)).set("ticket", m_opt.ticket(g.session)));
}

Reply DeskBroker::started(const Json &p)
{
    const bool ready = current(p) && m_offer->stage == (m_offer->macro() ? Stage::Allowed : Stage::Signed);
    if (!ready || m_offer->started) return Reply::fail("nothing to start");
    m_offer->started = true;
    note("info", m_offer->who() + ": started (" + m_offer->what() + ")" + (m_opt.config.ask ? ", allowed at this machine" : ", without asking"));
    return Reply::ok();
}

// What was typed is never part of this: only how much.
Reply DeskBroker::ended(const Json &p)
{
    if (!current(p)) return Reply::fail("nothing is running");
    const std::string reason = p["reason"].asString();
    const Ending &e = endingFor(reason);
    std::vector<std::string> parts{e.words};
    if (m_offer->macro()) parts.push_back(std::to_string(count(p, "steps")) + " of " + plural(count(p, "of"), "step"));
    if (count(p, "seconds") > 0) parts.push_back(plural(count(p, "seconds"), "second"));
    if (count(p, "characters") > 0) parts.push_back("typed " + plural(count(p, "characters"), "character"));
    if (count(p, "keys") > 0) parts.push_back(std::to_string(count(p, "keys")) + (count(p, "keys") == 1 ? " key press" : " key presses"));
    if (count(p, "clicks") > 0) parts.push_back(plural(count(p, "clicks"), "click"));
    std::string detail;
    for (const std::string &s : parts) detail += (detail.empty() ? "" : ", ") + s;
    finish(e.outcome, reason == "done" ? "" : e.reason, detail);
    return Reply::ok();
}

} // namespace updraft::agent
