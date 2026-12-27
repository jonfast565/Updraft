// The agent's half of screen sharing: the owner's settings, the tray app's part, who may be that tray app, and what
// the history says. No screen is involved.
#include "RootText.h"
#include "updraft/agent/AgentConfig.h"
#include "updraft/agent/CommandExecutor.h"
#include "updraft/agent/DeskBroker.h"
#include "updraft/model/SettingsSchema.h"
#include "updraft/agent/DeskEndpoint.h"
#include "updraft/base/Crypto.h"

#include "Files.h"
#include "Joined.h"
#include "Test.h"
#include "TestLoop.h"
#include "TestUtil.h"

#include <map>

using namespace updraft;
using namespace updraft::agent;
using base::Json;
using fleet::Command;
using fleet::CommandAction;
using fleet::DesktopGrant;

namespace
{

struct Rig
{
    test::TempDir dir;
    DeskBroker::Clock::time_point clock = DeskBroker::Clock::now();
    base::TimePoint now = base::Time::now();
    std::map<std::string, std::pair<std::string, std::string>> results;
    std::vector<std::string> history;
    std::string output;
    bool nobody = false;
    int opened = 0;
    std::string openProblem = "not here", pass, helperProblem;
    int helpers = 0, locks = 0, attentions = 0;
    base::Crypto::KeyPair machine = base::Crypto::generateKeyPair();
    std::unique_ptr<MachineIdentity> me = test::Joined::in(dir.path(), std::string(64, 'a'), machine);
    std::unique_ptr<DeskBroker> broker;

    explicit Rig(AgentConfig::Desktop config = { true, true, true, true, 60, 60 })
    {
        DeskBroker::Options o
        {
            config,
            "https://fleet.example.com/",
            std::string(64, 'a'),
            me.get(),
            {},
            [](const std::string& session)
            {
                return "pass-" + session;
            }
        };

        DeskBroker::Host h;
        h.result = [this](const std::string& id, const std::string& outcome, const std::string& code)
        {
            results[id] = { outcome, code };
        };

        h.chunk = [this](const std::string&, const ScriptChunk& c)
        {
            output += c.data;
        };

        h.log = [this](const std::string&, const std::string& m)
        {
            history.push_back(m);
        };

        h.changed = [] {};
        h.openApp = [this]
        {
            ++opened;
            return openProblem;
        };

        h.openHelper = [this](const std::string& p)
        {
            ++helpers;
            pass = p;
            return helperProblem;
        };

        h.lockScreen = [this]
        {
            ++locks;
        };

        h.attention = [this]
        {
            ++attentions;
            return std::string();
        };

        h.nobody = [this]
        {
            return nobody;
        };

        h.clock = [this]
        {
            return clock;
        };

        h.now = [this]
        {
            return now;
        };

        broker = std::make_unique<DeskBroker>(test::TestLoop::loop(), std::move(o), std::move(h));
    }

    Json hello(const std::string& state = "active", const std::string& view = {}, const std::string& control = {})
    {
        Json p;
        const auto r = broker->handle("deskHello", p.set("state", state).set("view", view).set("control", control));
        REQUIRE(!r.failed());
        return r.result;
    }

    // The helper's side, with the pass it was started with.
    ipc::Reply helper(const std::string& method, Json p)
    {
        return broker->handle(method, p.set("id", "cmd-1").set("helper", pass));
    }

    Json helperHello(const std::string& state)
    {
        const auto r = helper("deskHello", Json().set("state", state).set("view", "").set("control", ""));
        REQUIRE_MESSAGE(!r.failed(), r.error);
        return r.result;
    }

    // From the command to a session that runs.
    void unattended(const std::string& state)
    {
        UPDRAFT_COMPARE(broker->start(session(), "the envelope"), std::string());
        REQUIRE(helperHello(state)["offer"].isObject());
        REQUIRE(!helper("deskAnswer", Json().set("allow", true)).failed());
        REQUIRE(
            !helper("deskSign", Json().set("key", base::Crypto::toBase64(std::string(32, 'h'))).set("code", "123456"))
                 .failed());
        REQUIRE(!helper("deskStarted", Json::Object()).failed());
    }

    ipc::Reply call(const std::string& method, Json p) { return broker->handle(method, p.set("id", "cmd-1")); }

    Command session(DesktopGrant::Scope scope = DesktopGrant::Scope::Control) const
    {
        Command c;
        c.id = "cmd-1";
        c.action = CommandAction::Desktop;
        c.expires = now + std::chrono::minutes(10);
        c.desktop.session = std::string(32, '1');
        c.desktop.scope = scope;
        c.desktop.minutes = 480;
        c.desktop.viewerKey = std::string(32, 'v');
        c.desktop.relay = "wss://fleet.example.com:8445";
        return c;
    }

    Command macro() const
    {
        Command c = session();
        c.action = CommandAction::Macro;
        c.macro = *fleet::Macro::parse(R"({"name":"Hi","steps":[{"text":"secret words"}]})", nullptr);
        return c;
    }

    std::string all() const
    {
        std::string s = output;

        for (const std::string& h : history)
        {
            s += h + "\n";
        }

        return s;
    }
};

} // namespace

class TstDeskBroker
{
public:
    void ownersSettingsDecide()
    {
        const auto code = [](AgentConfig::Desktop d, bool macro, DesktopGrant::Scope scope)
        {
            Rig r(d);
            r.hello();
            return r.broker->start(macro ? r.macro() : r.session(scope));
        };

        using S = DesktopGrant::Scope;
        UPDRAFT_COMPARE(code({}, false, S::View), std::string("desktop-off"));
        UPDRAFT_COMPARE(code({}, true, S::View), std::string("desktop-off"));
        UPDRAFT_COMPARE(code({ true, false, false, true, 60, 60 }, false, S::View), std::string());
        UPDRAFT_COMPARE(code({ true, false, true, true, 60, 60 }, false, S::Control), std::string("control-off"));
        UPDRAFT_COMPARE(code({ true, true, false, true, 60, 60 }, true, S::View), std::string("macros-off"));
        Rig r;
        r.hello();
        Command c = r.session();
        c.desktop.relay = "wss://elsewhere.example.com";
        UPDRAFT_COMPARE(r.broker->start(c), std::string("relay-host"));
    }

    // The agent opens the app for whoever is at the screen, and asks then what it could not ask before.
    void opensTheAppWhenItIsNotRunning()
    {
        {
            Rig r;
            r.openProblem.clear();
            UPDRAFT_COMPARE(r.broker->start(r.session()), std::string());
            UPDRAFT_COMPARE(r.opened, 1);
            UPDRAFT_COMPARE(r.broker->start(r.session()), std::string("busy"));
            REQUIRE((!r.hello("unknown").contains("offer")));
            REQUIRE((r.hello().contains("offer")));
            REQUIRE((!r.call("deskAnswer", Json().set("allow", true)).failed()));
        }

        Rig locked;
        locked.openProblem.clear();
        UPDRAFT_COMPARE(locked.broker->start(locked.session()), std::string());
        REQUIRE((!locked.hello("locked").contains("offer")));
        UPDRAFT_COMPARE(locked.results["cmd-1"].second, std::string("locked"));

        Rig late;
        late.openProblem.clear();
        UPDRAFT_COMPARE(late.broker->start(late.session()), std::string());
        late.clock += std::chrono::seconds(31);
        UPDRAFT_TRY(late.results.count("cmd-1") == 1, 3000);
        UPDRAFT_COMPARE(late.results["cmd-1"].second, std::string("no-tray"));

        Rig off({ false, true, true, true, 60, 60 });
        UPDRAFT_COMPARE(off.broker->start(off.session()), std::string("desktop-off"));
        Rig empty;
        empty.nobody = true;
        UPDRAFT_COMPARE(empty.broker->start(empty.session()), std::string("no-user"));
        UPDRAFT_COMPARE(off.opened + empty.opened, 0);
    }

    void trayAppMustBeThereAndAble()
    {
        Rig r;
        UPDRAFT_COMPARE(r.broker->start(r.session()), std::string("no-tray"));
        r.nobody = true; // a machine at its login screen: there is no one the app could run for
        UPDRAFT_COMPARE(r.broker->start(r.session()), std::string("no-user"));
        r.nobody = false;
        r.hello("locked");
        UPDRAFT_COMPARE(r.broker->start(r.session()), std::string("locked"));
        r.hello("no-user");
        UPDRAFT_COMPARE(r.broker->start(r.session()), std::string("no-user"));
        r.hello("unknown");
        UPDRAFT_COMPARE(r.broker->start(r.session()), std::string("session-unknown"));
        r.hello("active", "", "unsupported here");
        UPDRAFT_COMPARE(r.broker->start(r.session()), std::string("control-unsupported"));
        UPDRAFT_COMPARE(r.broker->start(r.macro()), std::string("control-unsupported"));
        r.hello("active", "", "allow Updraft in the settings"); // it could, but nobody turned the switch on yet
        UPDRAFT_COMPARE(r.broker->start(r.session()), std::string("no-permission"));
        r.clock += std::chrono::seconds(16);
        UPDRAFT_COMPARE(r.broker->start(r.session()), std::string("no-tray"));
        r.hello();
        UPDRAFT_COMPARE(r.broker->start(r.session()), std::string());
        UPDRAFT_COMPARE(r.broker->start(r.session()), std::string("busy"));
        // every refusal is in the history and waits for the tray app's notification
        REQUIRE(r.all().find("an unknown approver asked to see and control this screen: refused (locked)") !=
                std::string::npos);
        REQUIRE(r.hello()["notices"].size() > 0);
        UPDRAFT_COMPARE(r.hello()["notices"].size(), std::size_t(0));
    }

    void aSessionFromOfferToEnd()
    {
        Rig r;
        r.hello();
        REQUIRE(r.call("deskSign", Json::Object()).failed());
        UPDRAFT_COMPARE(r.broker->start(r.session(), "the envelope"), std::string());
        const Json offer = r.hello()["offer"];
        UPDRAFT_COMPARE(offer["command"].asString(),
                        std::string("the envelope")); // the tray app reads what is asked for from this
        REQUIRE((!offer.contains("scope") && !offer.contains("operator") && !offer.contains("relay")));
        UPDRAFT_COMPARE(offer["minutes"].asInt(), std::int64_t(60)); // the owner's limit, not the 480 asked for
        REQUIRE(offer["ask"].asBool());

        const std::string hostKey(32, 'h');
        Json key;
        key.set("key", base::Crypto::toBase64(hostKey));
        REQUIRE(r.call("deskSign", key).failed()); // not before the person said yes
        REQUIRE(!r.call("deskAnswer", Json().set("allow", true)).failed());
        const auto signedReply = r.call("deskSign", key);
        REQUIRE_MESSAGE(!signedReply.failed(), signedReply.error);
        REQUIRE(r.call("deskSign", key).failed()); // once
        const std::string transcript =
            fleet::SessionProof::text(std::string(32, '1'), std::string(32, 'v'), hostKey, std::string(64, 'a'));
        UPDRAFT_COMPARE(*base::Crypto::fromBase64(signedReply.result["machine_key"].asString(), 32),
                        r.machine.publicKey);
        REQUIRE(fleet::SessionProof::approvedBy(
            r.machine.publicKey, *base::Crypto::fromBase64(signedReply.result["signature"].asString(), 64),
            transcript));
        UPDRAFT_COMPARE(signedReply.result["ticket"].asString(), "pass-" + std::string(32, '1'));

        REQUIRE(!r.call("deskStarted", Json::Object()).failed());
        REQUIRE(!r.call("deskEnded",
                        Json().set("reason", "ended-here").set("seconds", 61).set("characters", 12).set("keys", 1))
                     .failed());
        UPDRAFT_COMPARE(r.results["cmd-1"].first, std::string("applied"));
        UPDRAFT_COMPARE(r.results["cmd-1"].second, std::string("ended-here"));
        REQUIRE_MESSAGE(
            r.all().find("someone at this machine ended it, 61 seconds, typed 12 characters, 1 key press") !=
                std::string::npos,
            r.all());
        REQUIRE(!r.broker->active());
    }

    void noAnswerRefusalAndExpiry()
    {
        {
            Rig r;
            r.hello();
            r.broker->start(r.session());
            REQUIRE(!r.call("deskAnswer", Json().set("allow", false)).failed());
            UPDRAFT_COMPARE(r.results["cmd-1"].second, std::string("denied"));
        }

        {
            Rig r;
            r.hello();
            r.broker->start(r.session());
            r.clock += std::chrono::seconds(10);
            r.hello();
            r.clock += std::chrono::seconds(10);
            r.hello();
            r.clock += std::chrono::seconds(10);
            r.hello();
            r.clock += std::chrono::seconds(6);
            r.hello();
            UPDRAFT_TRY(r.results.contains("cmd-1"), 5000);
            UPDRAFT_COMPARE(r.results["cmd-1"].second, std::string("no-answer"));
        }

        {
            Rig r;
            r.hello();
            r.broker->start(r.session());
            r.now += std::chrono::minutes(11);
            REQUIRE(r.call("deskAnswer", Json().set("allow", true)).failed());
            UPDRAFT_COMPARE(r.results["cmd-1"].second, std::string("expired"));
        }

        {
            Rig r;
            r.hello();
            r.broker->start(r.session());
            r.clock += std::chrono::seconds(20);
            UPDRAFT_TRY(r.results.contains("cmd-1"), 5000);
            UPDRAFT_COMPARE(r.results["cmd-1"].second, std::string("tray-gone"));
        }
    }

    // Updraft quit during a session and was started again at once: the new one says hello, but has no session.
    void aSessionNobodyHasIsOver()
    {
        Rig r;
        r.hello();
        r.broker->start(r.session());
        REQUIRE(!r.call("deskAnswer", Json().set("allow", true)).failed());

        for (int i = 0; i < 3; ++i)
        { // its own app keeps it, whoever else says hello
            r.clock += std::chrono::seconds(10);
            REQUIRE(!r.call("deskHello", Json().set("state", "active")).failed());
            r.hello();
        }

        test::TestLoop::runFor(std::chrono::milliseconds(1200));
        REQUIRE(r.broker->active());
        r.clock += std::chrono::seconds(10);
        r.hello();
        r.clock += std::chrono::seconds(6);
        r.hello();
        UPDRAFT_TRY(r.results.contains("cmd-1"), 5000);
        UPDRAFT_COMPARE(r.results["cmd-1"].second, std::string("tray-gone"));
        UPDRAFT_COMPARE(r.broker->start(r.session()), std::string()); // free again
    }

    void macroHistoryNeverHoldsItsText()
    {
        Rig r;
        r.hello();
        UPDRAFT_COMPARE(r.broker->start(r.macro()), std::string());
        r.call("deskAnswer", Json().set("allow", true));
        REQUIRE(r.call("deskSign", Json().set("key", base::Crypto::toBase64(std::string(32, 'h')))).failed());
        r.call("deskStarted", Json::Object());
        r.call("deskEnded", Json().set("reason", "done").set("steps", 1).set("of", 1).set("characters", 12));
        UPDRAFT_COMPARE(r.results["cmd-1"].first, std::string("applied"));
        REQUIRE_MESSAGE(r.all().find("1 of 1 step, typed 12 characters") != std::string::npos, r.all());
        REQUIRE(r.all().find("secret") == std::string::npos);
    }

    void onlyTheUserAtTheScreen()
    {
        ipc::Peer peer;
        const auto yes = [](const ipc::Peer&)
        {
            return true;
        };

        const auto no = [](const ipc::Peer&)
        {
            return false;
        };

        REQUIRE(!DeskEndpoint::authorize(Scope::System, peer, yes).empty()); // unidentified
        peer.known = true;
        REQUIRE(DeskEndpoint::authorize(Scope::System, peer, yes).empty());
        REQUIRE(!DeskEndpoint::authorize(Scope::System, peer, no).empty());
        REQUIRE(!DeskEndpoint::authorize(Scope::User, peer, yes).empty());
        peer.sameUser = true;
        REQUIRE(DeskEndpoint::authorize(Scope::User, peer, no).empty());
    }

    // A server nobody sits at: the fleet's settings turn the question off, and only a lock in the machine's own file keeps it.
    void theFleetTurnsTheQuestionOff()
    {
        const Json fleet = *Json::parse(R"({"desktop":{"enabled":true,"control":true,"ask":false}})");
        UPDRAFT_COMPARE(SettingsSchema::problem(fleet, SettingsSchema::Part::Everyday), std::string());
        const auto offered = [&](const std::vector<std::string>& locks)
        {
            const Json own = *Json::parse(
                R"({"policy_repo":"a/b","root_certificate":")" UPDRAFT_TEST_ROOT
                R"(","machine_id":"m","platform":"windows-x64","state_dir":"/s","ipc_name":"i","desktop":{"ask":true}})");
            std::string err;
            const auto c = AgentConfig::fromJson(SettingsSchema::overlay(own, fleet, locks).dump(), &err);
            REQUIRE_MESSAGE(c, err);
            Rig r(c->desktop);
            r.hello();
            UPDRAFT_COMPARE(r.broker->start(r.session(), "the envelope"), std::string());
            return r.hello()["offer"]["ask"].asBool();
        };

        REQUIRE(!offered({}));
        REQUIRE(offered({ "desktop.ask" }));
    }

    static AgentConfig::Desktop alone() { return { true, true, true, true, 60, 60, true }; }

    // The sign-in screen, a locked one, and no app: a helper does it, asks nobody, and leaves the machine as shut as it was.
    void withoutAnybodyThere()
    {
        Rig r(alone());
        r.nobody = true;
        r.unattended("no-user");
        REQUIRE((r.helpers == 1 && r.opened == 0 && r.pass.size() > 40));
        REQUIRE_MESSAGE(
            r.all().find("started (see and control this screen), without anybody there") != std::string::npos, r.all());
        r.helperHello("active"); // it signed in
        REQUIRE(!r.helper("deskEnded", Json().set("reason", "disconnected").set("state", "active")).failed());
        UPDRAFT_COMPARE(r.results["cmd-1"].second, std::string("disconnected"));
        UPDRAFT_COMPARE(r.locks, 1);
        REQUIRE(r.helper("deskHello", Json().set("state", "active")).failed()); // the pass was good for that one

        for (const auto& [before, after, locks] :
        {
            std::tuple{ "active", "active", 0 },
            { "locked", "locked", 0 },
            { "active", "secure", 0 },
            { "locked", "active", 1 }
        })
        {
            Rig one(alone());
            one.unattended(before);
            one.helperHello(after);
            one.helper("deskEnded", Json().set("reason", "ended-by-viewer").set("state", after));
            CHECK_MESSAGE(one.locks == locks, before << " to " << after);
        }
    }

    // Whoever is signed in sees it and can end it, but learns nothing with which to take the session's place.
    void theAppShowsWhoIsThere()
    {
        Rig r(alone());
        r.hello();
        UPDRAFT_COMPARE(r.broker->start(r.session(), "the envelope"), std::string());
        const std::string before = r.hello().dump();
        REQUIRE_MESSAGE((before.find("envelope") == std::string::npos && before.find(r.pass) == std::string::npos),
                        before);

        for (const char* m : { "deskAnswer", "deskSign", "deskStarted", "deskEnded", "deskAttention" })
        {
            CHECK_MESSAGE(
                r.call(m, Json().set("allow", true).set("key", base::Crypto::toBase64(std::string(32, 'h')))).failed(),
                m);
        }

        const auto guess = r.broker->handle("deskHello", Json().set("helper", "guess").set("state", "active"));
        REQUIRE(guess.failed());
        const auto offer = r.helperHello("active")["offer"];
        REQUIRE((offer.isObject() && !offer["ask"].asBool(true)));
        r.helper("deskAnswer", Json().set("allow", true));
        r.helper("deskSign", Json().set("key", base::Crypto::toBase64(std::string(32, 'h'))).set("code", "123456"));
        r.helper("deskStarted", Json::Object());
        const Json sharing = r.hello()["sharing"];
        REQUIRE((sharing["live"].asBool(false) && sharing["control"].asBool(false)));
        UPDRAFT_COMPARE(sharing["code"].asString(), std::string("123456"));
        REQUIRE(!r.helperHello("active")["end"].asBool(true));
        REQUIRE(!r.call("deskEnd", Json::Object()).failed());
        REQUIRE(r.helperHello("active")["end"].asBool(false));
        r.helper("deskEnded", Json().set("reason", "ended-here").set("state", "active"));
        UPDRAFT_COMPARE(r.results["cmd-1"], (std::pair<std::string, std::string>("applied", "ended-here")));
        REQUIRE(!r.hello()["sharing"].isObject());
    }

    void onlyWhereItCanAndMay()
    {
        Rig off; // the switch is off
        UPDRAFT_COMPARE(off.broker->start(off.session()), std::string("no-tray"));
        Rig broken(alone());
        broken.helperProblem = "not installed";
        UPDRAFT_COMPARE(broken.broker->start(broken.session()), std::string("no-helper"));
        REQUIRE(!broken.broker->active());
        Rig silent(alone()); // it never says hello
        UPDRAFT_COMPARE(silent.broker->start(silent.session()), std::string());
        silent.clock += DeskBroker::kOpensWithin + std::chrono::seconds(1);
        UPDRAFT_TRY(silent.results.contains("cmd-1"), 3000);
        UPDRAFT_COMPARE(silent.results["cmd-1"].second, std::string("no-helper"));
        Rig gone(alone()); // it dies after it signed in
        gone.unattended("no-user");
        gone.helperHello("active");
        gone.clock += DeskBroker::kTrayGone + std::chrono::seconds(1);
        UPDRAFT_TRY(gone.results.contains("cmd-1"), 3000);
        UPDRAFT_COMPARE(gone.results["cmd-1"].second, std::string("helper-gone"));
        UPDRAFT_COMPARE(gone.locks, 1);
        auto config = alone();
        config.control = false;
        Rig view(config); // the owner's other switches still count
        UPDRAFT_COMPARE(view.broker->start(view.session()), std::string("control-off"));
        Rig macro(alone()); // a macro is for a desktop somebody left open
        macro.nobody = true;
        UPDRAFT_COMPARE(macro.broker->start(macro.macro()), std::string("no-user"));
    }

    void ctrlAltDelIsForWhoeverControls()
    {
        Rig r(alone());
        UPDRAFT_COMPARE(r.broker->start(r.session()), std::string());
        r.helperHello("locked");
        REQUIRE(r.helper("deskAttention", Json::Object()).failed()); // not before the session runs
        r.helper("deskAnswer", Json().set("allow", true));
        r.helper("deskSign", Json().set("key", base::Crypto::toBase64(std::string(32, 'h'))));
        r.helper("deskStarted", Json::Object());
        REQUIRE(!r.helper("deskAttention", Json::Object()).failed());
        UPDRAFT_COMPARE(r.attentions, 1);
    }

    // It opens a locked machine, so a server's own signature is not enough.
    void aPersonApprovesThatSetting()
    {
        const Json fleet = *Json::parse(R"({"desktop":{"unattended":true}})");
        REQUIRE(!SettingsSchema::problem(fleet, SettingsSchema::Part::Everyday).empty());
        UPDRAFT_COMPARE(SettingsSchema::problem(fleet, SettingsSchema::Part::Protected), std::string());
    }

    void configAndExecutor()
    {
        const auto parse = [](const std::string& desktop, std::string* err)
        {
            return AgentConfig::fromJson(
                R"({"policy_repo":"a/b","root_certificate":")" UPDRAFT_TEST_ROOT
                R"(","machine_id":"m","platform":"macos-arm64","state_dir":"/s","ipc_name":"i")" +
                    desktop + "}",
                err);
        };

        std::string err;
        const auto off = parse("", &err);
        REQUIRE_MESSAGE(off, err);
        REQUIRE((!off->desktop.enabled && !off->desktop.control && !off->desktop.macros && off->desktop.ask &&
                 !off->desktop.unattended));
        const auto on =
            parse(R"(,"desktop":{"enabled":true,"control":true,"ask":false,"max_minutes":15,"max_fps":30})", &err);
        REQUIRE_MESSAGE(on, err);
        REQUIRE((on->desktop.enabled && on->desktop.control && !on->desktop.macros && !on->desktop.ask));
        UPDRAFT_COMPARE(on->desktop.maxMinutes, 15);
        REQUIRE(parse(R"(,"desktop":{"enabled":true,"ask":"no"})", &err)->desktop.ask); // anything but false asks
        REQUIRE(!parse(R"(,"desktop":{"max_fps":61})", &err));
        REQUIRE(!parse(R"(,"desktop":{"max_minutes":0})", &err));

        struct Plain : CommandTarget
        {
            void checkNow() override {}

            void setPaused(bool) override {}

            std::string deferralReason() const override { return {}; }

            std::vector<std::string> productNames() const override { return {}; }

            void acceptLicense(const std::string&, const std::string&) override {}

            bool install(const std::string&, const std::string&) override { return false; }

            bool rollback(const std::string&, const std::string&) override { return false; }
        } plain;

        Rig r;
        const auto refused = CommandExecutor(plain).run(r.session());
        UPDRAFT_COMPARE(refused.outcome + "/" + refused.code, std::string("refused/desktop-off"));
    }
};

UPDRAFT_CASE(TstDeskBroker, ownersSettingsDecide)
UPDRAFT_CASE(TstDeskBroker, opensTheAppWhenItIsNotRunning)
UPDRAFT_CASE(TstDeskBroker, trayAppMustBeThereAndAble)
UPDRAFT_CASE(TstDeskBroker, aSessionFromOfferToEnd)
UPDRAFT_CASE(TstDeskBroker, noAnswerRefusalAndExpiry)
UPDRAFT_CASE(TstDeskBroker, aSessionNobodyHasIsOver)
UPDRAFT_CASE(TstDeskBroker, macroHistoryNeverHoldsItsText)
UPDRAFT_CASE(TstDeskBroker, onlyTheUserAtTheScreen)
UPDRAFT_CASE(TstDeskBroker, theFleetTurnsTheQuestionOff)
UPDRAFT_CASE(TstDeskBroker, withoutAnybodyThere)
UPDRAFT_CASE(TstDeskBroker, theAppShowsWhoIsThere)
UPDRAFT_CASE(TstDeskBroker, onlyWhereItCanAndMay)
UPDRAFT_CASE(TstDeskBroker, ctrlAltDelIsForWhoeverControls)
UPDRAFT_CASE(TstDeskBroker, aPersonApprovesThatSetting)
UPDRAFT_CASE(TstDeskBroker, configAndExecutor)
