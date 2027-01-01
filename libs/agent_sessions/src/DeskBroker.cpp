#include "updraft/agent_sessions/DeskBroker.h"

#include "updraft/agent_sessions/SessionBroker.h"

#include "updraft/base/Crypto.h"
#include "updraft/fleet/DeskEnding.h"
#include "updraft/fleet/SessionProof.h"

#include <algorithm>
#include <map>
#include <utility>

namespace updraft::agent
{

using base::Json;
using ipc::Reply;

std::int64_t DeskBroker::count(const Json& p, const char* key)
{
    return std::clamp<std::int64_t>(p[key].asInt(0), 0, 1000000000);
}

std::string DeskBroker::Offer::what() const
{
    if (macro())
    {
        return "play the macro \"" + command.macro.name + "\"";
    }

    return control ? "see and control this screen" : "see this screen";
}

std::string DeskBroker::Offer::who() const
{
    return by.describe();
}

DeskBroker::DeskBroker(io::Scheduler& scheduler, Options options, Host host)
    : m_opt(std::move(options)),
      m_host(std::move(host)),
      m_timer(scheduler)
{
    m_timer.setRepeating(true);

    const auto callback = [this]
    {
        tick();
    };

    m_timer.setCallback(callback);
}

std::string DeskBroker::start(const fleet::Command& c, const std::string& envelope, const fleet::ApprovedBy& by)
{
    Offer offer;
    offer.command = c;
    offer.envelope = envelope;
    offer.by = by;
    offer.trust = m_host.trust(by);
    offer.control = c.desktop.scope == fleet::DesktopGrant::Scope::Control && m_opt.config.control;
    std::string why = refusal(c);

    if (why == "no-tray" || (why.empty() && unattended(c)))
    {
        why = open(&offer);
    }

    if (!why.empty())
    {
        note("warn", offer.who() + " asked to " + offer.what() + ": refused (" + why + ")");
        return why;
    }

    const int asked = c.action == fleet::CommandAction::Macro ? m_opt.config.maxMinutes : c.desktop.minutes;

    offer.minutes = std::min(asked, m_opt.config.maxMinutes);
    offer.stageAt = m_host.clock();
    m_offer = std::move(offer);

    if (m_offer->stage == Stage::Offered)
    {
        narrow();
    }

    m_timer.start(std::chrono::seconds(1));
    m_host.changed();
    return {};
}

bool DeskBroker::unattended(const fleet::Command& c) const
{
    return m_opt.config.unattended && m_host.openHelper && c.action == fleet::CommandAction::Desktop;
}

std::string DeskBroker::open(Offer* o)
{
    const bool helper = unattended(o->command);

    if (helper)
    {
        o->pass = base::Crypto::toBase64(base::Crypto::randomBytes(32));
        m_helper = {};
    }

    const std::string failed = helper ? m_host.openHelper(o->pass) : m_host.openApp();

    o->stage = Stage::Opening;

    if (failed.empty())
    {
        return {};
    }

    note("warn", (helper ? "the screen could not be shared without anybody there: "
                         : "the Updraft app is not running, and could not be opened: ") +
                     failed);
    return helper ? "no-helper" : "no-tray";
}

std::string DeskBroker::refusal(const fleet::Command& c) const
{
    if (const std::string why = ownerRefusal(c); !why.empty())
    {
        return why;
    }

    if (m_offer)
    {
        return "busy";
    }

    return unattended(c) ? "" : trayRefusal(c);
}

// What the owner's settings allow. Nothing in a command can change them.
std::string DeskBroker::ownerRefusal(const fleet::Command& c) const
{
    if (!m_opt.config.enabled)
    {
        return "desktop-off";
    }

    if (c.action == fleet::CommandAction::Macro)
    {
        return m_opt.config.macros ? "" : "macros-off";
    }

    return relayIsOurs(c.desktop.relay) ? "" : "relay-host";
}

// What the system could do but hasn't been allowed to is not the same as what it can't: the first has a switch, on that
// machine.
std::string DeskBroker::lacks(const std::string& why, const char* unsupported)
{
    return why.starts_with("allow ") ? "no-permission" : unsupported;
}

std::string DeskBroker::trayRefusal(const fleet::Command& c) const
{
    if (!present(m_tray))
    {
        return m_host.nobody() ? "no-user" : "no-tray";
    }

    if (m_tray.state == "locked" || m_tray.state == "secure")
    {
        return "locked";
    }

    if (m_tray.state == "no-user")
    {
        return "no-user";
    }

    if (m_tray.state != "active")
    {
        return "session-unknown";
    }

    const bool macro = c.action == fleet::CommandAction::Macro;

    if (!macro && !m_tray.view.empty())
    {
        return lacks(m_tray.view, "view-unsupported");
    }

    return macro && !m_tray.control.empty() ? lacks(m_tray.control, "control-unsupported") : "";
}

void DeskBroker::narrow()
{
    Offer& offer = *m_offer;
    const std::string& lacking = worker().control;

    offer.whyNotControl = offer.command.desktop.scope != fleet::DesktopGrant::Scope::Control ? "view-only"
                          : !m_opt.config.control                                            ? "control-off"
                          : !lacking.empty() ? lacks(lacking, "control-unsupported")
                                             : "";
    offer.control = offer.whyNotControl.empty();
}

// Only of a session that is there to be asked: the next one may be another kind. A helper finds out by itself.
void DeskBroker::describe(fleet::Abilities* out) const
{
    using Why = fleet::Abilities::Why;
    using fleet::CommandAction;
    const bool helped = m_opt.config.unattended && m_host.openHelper;

    if (!present(m_tray))
    {
        const bool known = m_tray.seen != Clock::time_point{} || m_host.window();

        if (!known)
        {
            out->lack(CommandAction::Macro, Why::NoWindow);
        }

        if (!known && !helped)
        {
            out->lack(CommandAction::Desktop, Why::NoWindow);
        }

        return;
    }

    const auto never = [this](const std::string& why)
    {
        return m_tray.state == "active" && !why.empty() && lacks(why, "never") == "never";
    };

    if (never(m_tray.view) || never(m_tray.control))
    {
        out->lack(CommandAction::Macro, Why::NoScreen);
    }

    if (never(m_tray.view) && !helped)
    {
        out->lack(CommandAction::Desktop, Why::NoScreen);
    }
}

// Locked or not, signed in or not: only what the system can't do stands in the way.
std::string DeskBroker::helperRefusal() const
{
    return m_helper.view.empty() ? "" : lacks(m_helper.view, "view-unsupported");
}

bool DeskBroker::relayIsOurs(const std::string& relay) const
{
    return SessionBroker::relayIsOurs(relay, m_opt.reportUrl);
}

bool DeskBroker::present(const Tray& t) const
{
    return t.seen != Clock::time_point{} && m_host.clock() - t.seen < kTrayGone;
}

// What there was to ask of the app at the start is asked now.
bool DeskBroker::offer()
{
    if (const std::string why = m_offer->helper() ? helperRefusal() : trayRefusal(m_offer->command); !why.empty())
    {
        finish("refused", why);
        return false;
    }

    narrow();
    m_offer->stage = Stage::Offered;
    m_offer->stageAt = m_host.clock();
    return true;
}

// Once a second while something is offered or running.
void DeskBroker::tick()
{
    if (!m_offer)
    {
        m_timer.stop();
        return;
    }

    const auto age = m_host.clock() - m_offer->stageAt;

    if (m_offer->stage == Stage::Opening)
    {
        if (age <= kOpensWithin)
        {
            return;
        }

        if (m_offer->helper())
        {
            return finish("refused", "no-helper", "what shares the screen without anybody there did not start");
        }

        if (present(m_tray))
        {
            offer();
        }
        else
        {
            finish("refused", m_host.nobody() ? "no-user" : "no-tray", "the Updraft app did not start");
        }

        return;
    }

    // one that was started anew says hello as well, but knows nothing of the session
    const bool dropped = m_offer->stage != Stage::Offered && m_host.clock() - m_offer->heldAt >= kTrayGone;
    if (!present(worker()) || dropped)
    {
        if (m_offer->endWanted)
        {
            return finish("applied", "ended-here", "someone at this machine ended it");
        }

        if (m_offer->helper())
        {
            return finish("failed", "helper-gone", "what shared the screen went away");
        }

        return finish("failed", "tray-gone", "the Updraft app went away");
    }

    if (m_offer->stage == Stage::Offered && age > kAnswerWithin)
    {
        return finish("refused", "no-answer", "nobody answered");
    }

    // the tray app ends a session itself; this is for one that no longer does
    if (m_offer->stage != Stage::Offered && age > std::chrono::minutes(m_offer->minutes + 6))
    {
        finish("failed", "timeout", "it did not end in time");
    }
}

void DeskBroker::finish(const std::string& outcome, const std::string& code, const std::string& detail)
{
    const Offer offer = *m_offer;

    m_offer.reset();
    m_timer.stop();

    if (offer.opened)
    {
        m_host.lockScreen(); // whoever comes to the machine next finds it as shut as it was
    }

    note(outcome == "applied" ? "info" : "warn", offer.who() + ": " + (offer.started ? "ended" : "did not start") +
                                                     " (" + offer.what() + ")" + (detail.empty() ? "" : ", " + detail));
    m_host.chunk(offer.command.id, { 1, "out", (detail.empty() ? code : detail) + "\n" });
    m_host.result(offer.command.id, outcome, code);
    m_host.changed();
}

void DeskBroker::note(const std::string& level, const std::string& text)
{
    m_host.log(level, "desktop: " + text);
    m_notices.push_back(text);

    if (m_notices.size() > 20)
    {
        m_notices.erase(m_notices.begin());
    }

    m_host.changed();
}

Reply DeskBroker::handle(const std::string& method, const Json& params)
{
    using Fn = Reply (DeskBroker::*)(const Json&);

    static const std::map<std::string, Fn> table
    {
        {
            "deskHello",
            &DeskBroker::hello
        },
        {
            "deskAnswer",
            &DeskBroker::answer
        },
        {
            "deskSign",
            &DeskBroker::sign
        },
        {
            "deskStarted",
            &DeskBroker::started
        },
        {
            "deskNow",
            &DeskBroker::now
        },
        {
            "deskEnded",
            &DeskBroker::ended
        },
        {
            "deskEnd",
            &DeskBroker::end
        },
        {
            "deskAttention",
            &DeskBroker::attention
        }
    };

    const auto it = table.find(method);

    return it == table.end() ? Reply::fail("unknown method '" + method + "'") : (this->*it->second)(params);
}

Json DeskBroker::offerJson() const
{
    const Offer& offer = *m_offer;
    Json groups = Json::Array{};

    for (const std::string& g : m_opt.hostGroups)
    {
        groups.push(g);
    }

    return Json()
        .set("trust", offer.trust)
        .set("id", offer.command.id)
        .set("stage", offer.stage == Stage::Offered ? "offered" : "running")
        .set("command", offer.envelope)
        .set("machine", m_opt.machineId)
        .set("host_groups", std::move(groups))
        .set("ask", m_opt.config.ask && !offer.helper())
        .set("minutes", offer.minutes)
        .set("fps", m_opt.config.maxFps)
        .set("macros", m_opt.config.macros)
        .set("control", offer.control)
        .set("why_not_control", offer.whyNotControl)
        .set("sound", m_opt.config.sound)
        .set("microphone", m_opt.config.microphone && !offer.helper())
        .set("hold", m_opt.config.holdInput);
}

// For the banner: the tray app has no part in it, but whoever is there sees who else is, and can end it.
Json DeskBroker::sharingJson() const
{
    const Offer& offer = *m_offer;

    return Json()
        .set("who", offer.who())
        .set("control", offer.controls)
        .set("hears", offer.sound.hears)
        .set("speaks", offer.sound.speaks)
        .set("live", offer.started)
        .set("code", offer.code)
        .set("hold", m_opt.config.holdInput);
}

void DeskBroker::look(const std::string& state)
{
    Offer& offer = *m_offer;
    const bool shut = state == "locked" || state == "no-user";

    if (shut)
    {
        offer.wasShut = true;
    }

    if (shut)
    {
        offer.opened = false;
    }
    else if (state == "active" && offer.wasShut && offer.started)
    {
        offer.opened = true;
    }
}

Reply DeskBroker::hello(const Json& p)
{
    const std::string pass = p["helper"].asString();
    const bool helper = !pass.empty();

    if (helper && (!m_offer || pass != m_offer->pass))
    {
        return Reply::fail("refused: this session is over");
    }

    fleet::Abilities before;
    fleet::Abilities after;

    describe(&before);

    (helper ? m_helper : m_tray) =
        Tray
        {
            m_host.clock(),
            p["state"].asString(),
            p["view"].asString(),
            p["control"].asString()
        };

    if (helper)
    {
        look(p["state"].asString());
    }

    describe(&after);

    if (before != after)
    {
        m_host.able();
    }

    const bool mine = m_offer && m_offer->helper() == helper;

    if (mine && m_offer->stage == Stage::Opening && worker().state != "unknown")
    {
        offer(); // it may still be finding out
    }

    if (current(p))
    {
        m_offer->heldAt = m_host.clock();
    }

    Json json;
    Json notices = Json::Array{};

    if (!helper)
    {
        for (const std::string& n : m_notices)
        {
            notices.push(n);
        }

        m_notices.clear();
    }

    json.set("notices", std::move(notices));

    if (mine && m_offer && m_offer->stage != Stage::Opening)
    {
        json.set("offer", offerJson());
    }

    if (!helper && m_offer && m_offer->helper() && m_offer->stage == Stage::Signed)
    {
        json.set("sharing", sharingJson());
    }

    if (helper && m_offer)
    {
        json.set("end", m_offer->endWanted);
    }

    return Reply::ok(std::move(json));
}

Reply DeskBroker::answer(const Json& p)
{
    if (!current(p) || m_offer->stage != Stage::Offered)
    {
        return Reply::fail("nothing is waiting for an answer");
    }

    if (!p["allow"].asBool(false))
    {
        const bool silent = p["why"].asString() == "no-answer";

        finish("refused", silent ? "no-answer" : "denied",
               silent ? "nobody answered" : "it was refused at this machine");
        return Reply::ok();
    }

    if (m_offer->command.expires <= m_host.now())
    {
        finish("refused", "expired", "the request had expired");
        return Reply::fail("the request has expired");
    }

    if (!p["control"].asBool(true)) // the person there said so
    {
        m_offer->onlySeeing = true;

        if (m_offer->control)
        {
            m_offer->control = false;
            m_offer->whyNotControl = "only-see";
        }
    }

    m_offer->stage = Stage::Allowed;
    m_offer->stageAt = m_offer->heldAt = m_host.clock();
    return Reply::ok();
}

// Signs the handshake of the session the person allowed: once, and only for the keys this offer names.
Reply DeskBroker::sign(const Json& p)
{
    if (!current(p) || m_offer->stage != Stage::Allowed || m_offer->macro())
    {
        return Reply::fail("no session to sign");
    }

    const auto hostKey = base::Crypto::fromBase64(p["key"].asString(), 32);

    if (!hostKey)
    {
        return Reply::fail("key must be a base64 X25519 public key");
    }

    const fleet::DesktopGrant& grant = m_offer->command.desktop;
    const std::string signature =
        m_opt.identity
            ? m_opt.identity->sign(DocumentKind::Session,
                                   fleet::SessionProof::text(grant.session, grant.viewerKey, *hostKey, m_opt.machineId))
            : std::string();

    if (signature.empty())
    {
        return Reply::fail("this machine has not joined its fleet");
    }

    m_offer->stage = Stage::Signed;
    m_offer->code = p["code"].asString().substr(0, 6);

    if (m_offer->helper())
    {
        m_host.changed();
    }

    return Reply::ok(Json()
                         .set("machine", m_opt.machineId)
                         .set("machine_key", base::Crypto::toBase64(m_opt.identity->key()))
                         .set("signature", base::Crypto::toBase64(signature))
                         .set("ticket", m_opt.ticket(grant.session)));
}

Reply DeskBroker::started(const Json& p)
{
    const bool ready = current(p) && m_offer->stage == (m_offer->macro() ? Stage::Allowed : Stage::Signed);
    if (!ready || m_offer->started)
    {
        return Reply::fail("nothing to start");
    }

    m_offer->started = true;
    note("info", m_offer->who() + ": started (" + m_offer->what() + ")" +
                     (m_offer->helper()  ? ", without anybody there"
                      : m_opt.config.ask ? ", allowed at this machine"
                                         : ", without asking"));
    return Reply::ok();
}

// Taking control needs no question of its own: whoever is there said yes to it at the start, and sees it on the banner.
Reply DeskBroker::now(const Json& p)
{
    const bool controls = p["controls"].asBool(false);

    const Offer::Sound sound
    {
        p["hears"].asBool(false),
        p["listens"].asBool(false),
        p["speaks"].asBool(false)
    };

    if (!current(p) || !m_offer->started || (controls && !m_offer->control) || !maySound(sound))
    {
        return Reply::fail("refused");
    }

    // The microphone is the one that whoever was there may want to know of later; the rest is in the summary.
    if (m_offer->sound.listens != sound.listens)
    {
        m_host.log("info",
                   "desktop: " + m_offer->who() +
                       (sound.listens ? ": listens to the microphone" : ": stopped listening to the microphone"));
    }

    if (std::exchange(m_offer->sound, sound) != sound)
    {
        m_host.changed();
    }

    if (std::exchange(m_offer->controls, controls) != controls)
    {
        m_host.log("info", "desktop: " + m_offer->who() + (controls ? ": took control" : ": gave control back"));
        m_host.changed();
    }

    return Reply::ok();
}

bool DeskBroker::maySound(const Offer::Sound& sound) const
{
    const Offer& offer = *m_offer;
    const bool any = sound.hears || sound.speaks;

    return (!any || (m_opt.config.sound && !offer.onlySeeing)) &&
           (!sound.listens || (m_opt.config.microphone && !offer.helper() && !offer.onlySeeing));
}

// The End button of the banner, when a helper has the session.
Reply DeskBroker::end(const Json&)
{
    if (!m_offer || !m_offer->helper())
    {
        return Reply::fail("nothing is running");
    }

    m_offer->endWanted = true;
    m_host.changed();
    return Reply::ok();
}

// Only while the viewer controls the screen, and only from its helper.
Reply DeskBroker::attention(const Json& p)
{
    const bool may = m_offer && m_offer->helper() && m_offer->started && p["helper"].asString() == m_offer->pass &&
                     m_offer->controls;
    if (!may)
    {
        return Reply::fail("refused");
    }

    const std::string why = m_host.attention();

    if (why.empty())
    {
        return Reply::ok();
    }

    note("warn", "Ctrl+Alt+Del could not be pressed: " + why);
    return Reply::fail(why);
}

// What was typed is never part of this: only how much.
Reply DeskBroker::ended(const Json& p)
{
    if (!current(p))
    {
        return Reply::fail("nothing is running");
    }

    if (m_offer->helper())
    {
        look(p["state"].asString());
    }

    const std::string reason = p["reason"].asString();
    const auto one = fleet::DeskEnding::of(reason);
    std::vector<std::string> parts{ one.words };

    if (m_offer->macro())
    {
        parts.push_back(std::to_string(count(p, "steps")) + " of " + fleet::DeskEnding::plural(count(p, "of"), "step"));
    }

    std::string detail;

    for (const std::string& part : parts)
    {
        detail += (detail.empty() ? "" : ", ") + part;
    }

    detail += fleet::DeskEnding::Counts
    {
        count(p, "seconds"), count(p, "characters"), count(p, "keys"), count(p, "clicks"), count(p, "controlled"),
        count(p, "heard"), count(p, "listened"), count(p, "spoke")
    }
                  .text();
    finish(one.outcome, one.code(), detail);
    return Reply::ok();
}

} // namespace updraft::agent
