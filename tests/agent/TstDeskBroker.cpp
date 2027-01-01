// The agent's half of screen sharing: the owner's settings, the tray app's part, who may be that tray app, and what
// the history says. No screen is involved.
#include "DeskBrokerRig.h"
#include "support/RootText.h"
#include "support/Test.h"
#include "support/TestLoop.h"
#include "support/TestUtil.h"
#include "updraft/agent/DeskEndpoint.h"
#include "updraft/agent/SystemLimits.h"
#include "updraft/agent_config/AgentConfig.h"
#include "updraft/agent_sessions/DeskBroker.h"
#include "updraft/base/Crypto.h"
#include "updraft/model/SettingsSchema.h"

#include <tuple>

using namespace updraft;
using namespace updraft::agent;
using base::Json;
using fleet::Command;
using fleet::DesktopGrant;

class TstDeskBroker
{
public:
    void ownersSettingsDecide()
    {
        const auto code = [](DesktopConfig d, bool macro, DesktopGrant::Scope scope)
        {
            DeskBrokerRig rig(d);

            rig.hello();
            return rig.broker->start(macro ? rig.macro() : rig.session(scope));
        };

        using S = DesktopGrant::Scope;

        UPDRAFT_COMPARE(code({}, false, S::View), std::string("desktop-off"));
        UPDRAFT_COMPARE(code({}, true, S::View), std::string("desktop-off"));
        UPDRAFT_COMPARE(code({ true, false, false, true, 60, 60 }, false, S::View), std::string());
        UPDRAFT_COMPARE(code({ true, false, true, true, 60, 60 }, false, S::Control), std::string()); // seeing
        UPDRAFT_COMPARE(code({ true, true, false, true, 60, 60 }, true, S::View), std::string("macros-off"));

        DeskBrokerRig rig;

        rig.hello();

        Command command = rig.session();
        command.desktop.relay = "wss://elsewhere.example.com";

        UPDRAFT_COMPARE(rig.broker->start(command), std::string("relay-host"));
    }

    // The agent opens the app for whoever is at the screen, and asks then what it could not ask before.
    void opensTheAppWhenItIsNotRunning()
    {
        {
            DeskBrokerRig rig;

            rig.openProblem.clear();
            UPDRAFT_COMPARE(rig.broker->start(rig.session()), std::string());
            UPDRAFT_COMPARE(rig.opened, 1);
            UPDRAFT_COMPARE(rig.broker->start(rig.session()), std::string("busy"));
            REQUIRE((!rig.hello("unknown").contains("offer")));
            REQUIRE((rig.hello().contains("offer")));
            REQUIRE((!rig.call("deskAnswer", Json().set("allow", true)).failed()));
        }

        DeskBrokerRig locked;

        locked.openProblem.clear();
        UPDRAFT_COMPARE(locked.broker->start(locked.session()), std::string());
        REQUIRE((!locked.hello("locked").contains("offer")));
        UPDRAFT_COMPARE(locked.results["cmd-1"].second, std::string("locked"));

        DeskBrokerRig late;

        late.openProblem.clear();
        UPDRAFT_COMPARE(late.broker->start(late.session()), std::string());
        late.clock += std::chrono::seconds(31);
        UPDRAFT_TRY(late.results.count("cmd-1") == 1, 3000);
        UPDRAFT_COMPARE(late.results["cmd-1"].second, std::string("no-tray"));

        DeskBrokerRig off({ false, true, true, true, 60, 60 });

        UPDRAFT_COMPARE(off.broker->start(off.session()), std::string("desktop-off"));

        DeskBrokerRig empty;
        empty.nobody = true;

        UPDRAFT_COMPARE(empty.broker->start(empty.session()), std::string("no-user"));
        UPDRAFT_COMPARE(off.opened + empty.opened, 0);
    }

    void trayAppMustBeThereAndAble()
    {
        DeskBrokerRig rig;

        UPDRAFT_COMPARE(rig.broker->start(rig.session()), std::string("no-tray"));
        rig.nobody = true; // a machine at its login screen: there is no one the app could run for
        UPDRAFT_COMPARE(rig.broker->start(rig.session()), std::string("no-user"));
        rig.nobody = false;
        rig.hello("locked");
        UPDRAFT_COMPARE(rig.broker->start(rig.session()), std::string("locked"));
        rig.hello("no-user");
        UPDRAFT_COMPARE(rig.broker->start(rig.session()), std::string("no-user"));
        rig.hello("unknown");
        UPDRAFT_COMPARE(rig.broker->start(rig.session()), std::string("session-unknown"));
        rig.hello("active", "", "unsupported here"); // the screen can still be seen; a macro is nothing without it
        UPDRAFT_COMPARE(rig.broker->start(rig.macro()), std::string("control-unsupported"));
        rig.hello("active", "", "allow Updraft in the settings"); // it could, but nobody turned the switch on yet
        UPDRAFT_COMPARE(rig.broker->start(rig.macro()), std::string("no-permission"));
        rig.clock += std::chrono::seconds(16);
        UPDRAFT_COMPARE(rig.broker->start(rig.session()), std::string("no-tray"));
        rig.hello();
        UPDRAFT_COMPARE(rig.broker->start(rig.session()), std::string());
        UPDRAFT_COMPARE(rig.broker->start(rig.session()), std::string("busy"));

        // every refusal is in the history and waits for the tray app's notification
        REQUIRE(rig.all().find("an unknown approver asked to see and control this screen: refused (locked)") !=
                std::string::npos);
        REQUIRE(rig.hello()["notices"].size() > 0);
        UPDRAFT_COMPARE(rig.hello()["notices"].size(), std::size_t(0));
    }

    void aSessionFromOfferToEnd()
    {
        DeskBrokerRig rig;

        rig.hello();
        REQUIRE(rig.call("deskSign", Json::Object()).failed());
        UPDRAFT_COMPARE(rig.broker->start(rig.session(), "the envelope"), std::string());

        const Json offer = rig.hello()["offer"];

        UPDRAFT_COMPARE(offer["command"].asString(),
                        std::string("the envelope")); // the tray app reads what is asked for from this
        REQUIRE((!offer.contains("scope") && !offer.contains("operator") && !offer.contains("relay")));
        UPDRAFT_COMPARE(offer["minutes"].asInt(), std::int64_t(60)); // the owner's limit, not the 480 asked for
        REQUIRE(offer["ask"].asBool());

        const std::string hostKey(32, 'h');
        Json key;

        key.set("key", base::Crypto::toBase64(hostKey));
        REQUIRE(rig.call("deskSign", key).failed()); // not before the person said yes
        REQUIRE(!rig.call("deskAnswer", Json().set("allow", true)).failed());

        const auto signedReply = rig.call("deskSign", key);

        REQUIRE_MESSAGE(!signedReply.failed(), signedReply.error);
        REQUIRE(rig.call("deskSign", key).failed()); // once

        const std::string transcript =
            fleet::SessionProof::text(std::string(32, '1'), std::string(32, 'v'), hostKey, std::string(64, 'a'));

        UPDRAFT_COMPARE(*base::Crypto::fromBase64(signedReply.result["machine_key"].asString(), 32),
                        rig.machine.publicKey);
        REQUIRE(fleet::SessionProof::approvedBy(
            rig.machine.publicKey, *base::Crypto::fromBase64(signedReply.result["signature"].asString(), 64),
            transcript));
        UPDRAFT_COMPARE(signedReply.result["ticket"].asString(), "pass-" + std::string(32, '1'));

        REQUIRE(!rig.call("deskStarted", Json::Object()).failed());
        REQUIRE(!rig.call("deskEnded",
                          Json().set("reason", "ended-here").set("seconds", 61).set("characters", 12).set("keys", 1))
                     .failed());
        UPDRAFT_COMPARE(rig.results["cmd-1"].first, std::string("applied"));
        UPDRAFT_COMPARE(rig.results["cmd-1"].second, std::string("ended-here"));
        REQUIRE_MESSAGE(
            rig.all().find("someone at this machine ended it, 61 seconds, typed 12 characters, 1 key press") !=
                std::string::npos,
            rig.all());
        REQUIRE(!rig.broker->active());
    }

    // What the owner, the system or the person there doesn't allow leaves a session that sees.
    void controlIsNarrowedAndWrittenDown()
    {
        const auto whyNot = [](const DesktopConfig& config, const std::string& lacking)
        {
            DeskBrokerRig rig(config);

            rig.hello("active", "", lacking);
            UPDRAFT_COMPARE(rig.broker->start(rig.session()), std::string());

            const Json offer = rig.hello("active", "", lacking)["offer"];

            REQUIRE(offer["control"].asBool(false) == offer["why_not_control"].asString().empty());
            return offer["why_not_control"].asString();
        };

        UPDRAFT_COMPARE(whyNot({ true, true, true, true, 60, 60 }, ""), std::string());
        UPDRAFT_COMPARE(whyNot({ true, false, true, true, 60, 60 }, ""), std::string("control-off"));
        UPDRAFT_COMPARE(whyNot({ true, true, true, true, 60, 60 }, "unsupported here"),
                        std::string("control-unsupported"));
        UPDRAFT_COMPARE(whyNot({ true, true, true, true, 60, 60 }, "allow Updraft in the settings"),
                        std::string("no-permission"));

        for (const bool onlySeeing : { false, true })
        {
            DeskBrokerRig rig;
            const Json controls = Json().set("controls", true);

            rig.hello();
            UPDRAFT_COMPARE(rig.broker->start(rig.session()), std::string());
            rig.hello();
            REQUIRE(!rig.call("deskAnswer", Json().set("allow", true).set("control", !onlySeeing)).failed());
            REQUIRE(!rig.call("deskSign", Json().set("key", base::Crypto::toBase64(std::string(32, 'h')))).failed());
            REQUIRE(rig.call("deskNow", controls).failed()); // not before it runs
            REQUIRE(!rig.call("deskStarted", Json::Object()).failed());
            REQUIRE(rig.call("deskNow", controls).failed() == onlySeeing);
            REQUIRE(!rig.call("deskNow", Json().set("controls", false)).failed());

            const std::string all = rig.all();

            REQUIRE_MESSAGE((all.find(": took control") == std::string::npos) == onlySeeing, all);
            REQUIRE_MESSAGE((all.find(": gave control back") == std::string::npos) == onlySeeing, all);
            REQUIRE_MESSAGE((all.find("started (see this screen)") != std::string::npos) == onlySeeing, all);
        }
    }

    // What the viewer may hear is the owner's to say, and of "only see" nothing is left.
    void soundIsNarrowedAndWrittenDown()
    {
        DesktopConfig both;
        both.enabled = both.sound = both.microphone = true;

        for (const bool onlySeeing : { false, true })
        {
            DeskBrokerRig rig(both);

            rig.hello();
            UPDRAFT_COMPARE(rig.broker->start(rig.session()), std::string());

            const Json offer = rig.hello()["offer"];

            REQUIRE((offer["sound"].asBool(false) && offer["microphone"].asBool(false)));
            REQUIRE(!rig.call("deskAnswer", Json().set("allow", true).set("control", !onlySeeing)).failed());
            REQUIRE(!rig.call("deskSign", Json().set("key", base::Crypto::toBase64(std::string(32, 'h')))).failed());
            REQUIRE(!rig.call("deskStarted", Json::Object()).failed());

            for (const char* const what : { "hears", "listens", "speaks" })
            {
                REQUIRE(rig.call("deskNow", Json().set(what, true)).failed() == onlySeeing);
            }

            rig.call("deskEnded", Json().set("reason", "done").set("heard", 61).set("listened", 1).set("spoke", 5));

            const std::string all = rig.all();

            REQUIRE_MESSAGE((all.find(": listens to the microphone") == std::string::npos) == onlySeeing, all);
            REQUIRE_MESSAGE(all.find("heard its sound for 61 seconds, listened to its microphone for 1 second, spoke "
                                     "for 5 seconds") != std::string::npos,
                            all);
        }

        DeskBrokerRig off; // neither switch is on

        off.hello();
        UPDRAFT_COMPARE(off.broker->start(off.session()), std::string());

        const Json offer = off.hello()["offer"];

        REQUIRE((!offer["sound"].asBool(true) && !offer["microphone"].asBool(true)));

        both.unattended = true;

        DeskBrokerRig nobody(both);

        nobody.unattended("no-user");
        REQUIRE(!nobody.helper("deskNow", Json().set("hears", true)).failed());
        REQUIRE(nobody.hello()["sharing"]["hears"].asBool(false));
        REQUIRE(nobody.helper("deskNow", Json().set("listens", true)).failed()); // there is nobody to ask
    }

    void noAnswerRefusalAndExpiry()
    {
        {
            DeskBrokerRig rig;

            rig.hello();
            rig.broker->start(rig.session());
            REQUIRE(!rig.call("deskAnswer", Json().set("allow", false)).failed());
            UPDRAFT_COMPARE(rig.results["cmd-1"].second, std::string("denied"));
        }

        {
            DeskBrokerRig rig;

            rig.hello();
            rig.broker->start(rig.session());
            rig.clock += std::chrono::seconds(10);
            rig.hello();
            rig.clock += std::chrono::seconds(10);
            rig.hello();
            rig.clock += std::chrono::seconds(10);
            rig.hello();
            rig.clock += std::chrono::seconds(6);
            rig.hello();
            UPDRAFT_TRY(rig.results.contains("cmd-1"), 5000);
            UPDRAFT_COMPARE(rig.results["cmd-1"].second, std::string("no-answer"));
        }

        {
            DeskBrokerRig rig;

            rig.hello();
            rig.broker->start(rig.session());
            rig.now += std::chrono::minutes(11);
            REQUIRE(rig.call("deskAnswer", Json().set("allow", true)).failed());
            UPDRAFT_COMPARE(rig.results["cmd-1"].second, std::string("expired"));
        }

        {
            DeskBrokerRig rig;

            rig.hello();
            rig.broker->start(rig.session());
            rig.clock += std::chrono::seconds(20);
            UPDRAFT_TRY(rig.results.contains("cmd-1"), 5000);
            UPDRAFT_COMPARE(rig.results["cmd-1"].second, std::string("tray-gone"));
        }
    }

    // Updraft quit during a session and was started again at once: the new one says hello, but has no session.
    void aSessionNobodyHasIsOver()
    {
        DeskBrokerRig rig;

        rig.hello();
        rig.broker->start(rig.session());
        REQUIRE(!rig.call("deskAnswer", Json().set("allow", true)).failed());

        for (int i = 0; i < 3; ++i)
        {
            // its own app keeps it, whoever else says hello
            rig.clock += std::chrono::seconds(10);
            REQUIRE(!rig.call("deskHello", Json().set("state", "active")).failed());
            rig.hello();
        }

        test::TestLoop::runFor(std::chrono::milliseconds(1200));
        REQUIRE(rig.broker->active());
        rig.clock += std::chrono::seconds(10);
        rig.hello();
        rig.clock += std::chrono::seconds(6);
        rig.hello();
        UPDRAFT_TRY(rig.results.contains("cmd-1"), 5000);
        UPDRAFT_COMPARE(rig.results["cmd-1"].second, std::string("tray-gone"));
        UPDRAFT_COMPARE(rig.broker->start(rig.session()), std::string()); // free again
    }

    void macroHistoryNeverHoldsItsText()
    {
        DeskBrokerRig rig;

        rig.hello();
        UPDRAFT_COMPARE(rig.broker->start(rig.macro()), std::string());
        rig.call("deskAnswer", Json().set("allow", true));
        REQUIRE(rig.call("deskSign", Json().set("key", base::Crypto::toBase64(std::string(32, 'h')))).failed());
        rig.call("deskStarted", Json::Object());
        rig.call("deskEnded", Json().set("reason", "done").set("steps", 1).set("of", 1).set("characters", 12));
        UPDRAFT_COMPARE(rig.results["cmd-1"].first, std::string("applied"));
        REQUIRE_MESSAGE(rig.all().find("1 of 1 step, typed 12 characters") != std::string::npos, rig.all());
        REQUIRE(rig.all().find("secret") == std::string::npos);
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

    // A server nobody sits at: the fleet's settings turn the question off, and only a lock in the machine's own file
    // keeps it.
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
            const auto config = AgentConfig::fromJson(SettingsSchema::overlay(own, fleet, locks).dump(), &err);

            REQUIRE_MESSAGE(config, err);

            DeskBrokerRig rig(config->desktop);

            rig.hello();
            UPDRAFT_COMPARE(rig.broker->start(rig.session(), "the envelope"), std::string());
            return rig.hello()["offer"]["ask"].asBool();
        };

        REQUIRE(!offered({}));
        REQUIRE(offered({ "desktop.ask" }));
    }

    static DesktopConfig alone() { return { true, true, true, true, 60, 60, true }; }

    // The sign-in screen, a locked one, and no app: a helper does it, asks nobody, and leaves the machine as shut as it
    // was.
    void withoutAnybodyThere()
    {
        DeskBrokerRig rig(alone());
        rig.nobody = true;

        rig.unattended("no-user");
        REQUIRE((rig.helpers == 1 && rig.opened == 0 && rig.pass.size() > 40));
        REQUIRE_MESSAGE(rig.all().find("started (see and control this screen), without anybody there") !=
                            std::string::npos,
                        rig.all());
        rig.helperHello("active"); // it signed in
        REQUIRE(!rig.helper("deskEnded", Json().set("reason", "disconnected").set("state", "active")).failed());
        UPDRAFT_COMPARE(rig.results["cmd-1"].second, std::string("disconnected"));
        UPDRAFT_COMPARE(rig.locks, 1);
        REQUIRE(rig.helper("deskHello", Json().set("state", "active")).failed()); // the pass was good for that one

        for (const auto& [before, after, locks] :
        {
            std::tuple{ "active", "active", 0 },
            { "locked", "locked", 0 },
            { "active", "secure", 0 },
            { "locked", "active", 1 }
        })
        {
            DeskBrokerRig one(alone());

            one.unattended(before);
            one.helperHello(after);
            one.helper("deskEnded", Json().set("reason", "ended-by-viewer").set("state", after));
            CHECK_MESSAGE(one.locks == locks, before << " to " << after);
        }
    }

    // Whoever is signed in sees it and can end it, but learns nothing with which to take the session's place.
    void theAppShowsWhoIsThere()
    {
        DeskBrokerRig rig(alone());

        rig.hello();
        UPDRAFT_COMPARE(rig.broker->start(rig.session(), "the envelope"), std::string());

        const std::string before = rig.hello().dump();

        REQUIRE_MESSAGE((before.find("envelope") == std::string::npos && before.find(rig.pass) == std::string::npos),
                        before);

        for (const char* m : { "deskAnswer", "deskSign", "deskStarted", "deskNow", "deskEnded", "deskAttention" })
        {
            CHECK_MESSAGE(
                rig.call(m, Json().set("allow", true).set("key", base::Crypto::toBase64(std::string(32, 'h'))))
                    .failed(),
                m);
        }

        const auto guess = rig.broker->handle("deskHello", Json().set("helper", "guess").set("state", "active"));

        REQUIRE(guess.failed());

        const auto offer = rig.helperHello("active")["offer"];

        REQUIRE((offer.isObject() && !offer["ask"].asBool(true)));
        rig.helper("deskAnswer", Json().set("allow", true));
        rig.helper("deskSign", Json().set("key", base::Crypto::toBase64(std::string(32, 'h'))).set("code", "123456"));
        rig.helper("deskStarted", Json::Object());

        const Json sharing = rig.hello()["sharing"];

        REQUIRE((sharing["live"].asBool(false) && !sharing["control"].asBool(true)));
        rig.helper("deskNow", Json().set("controls", true));
        REQUIRE(rig.hello()["sharing"]["control"].asBool(false));
        UPDRAFT_COMPARE(sharing["code"].asString(), std::string("123456"));
        REQUIRE(!rig.helperHello("active")["end"].asBool(true));
        REQUIRE(!rig.call("deskEnd", Json::Object()).failed());
        REQUIRE(rig.helperHello("active")["end"].asBool(false));
        rig.helper("deskEnded", Json().set("reason", "ended-here").set("state", "active"));
        UPDRAFT_COMPARE(rig.results["cmd-1"], (std::pair<std::string, std::string>("applied", "ended-here")));
        REQUIRE(!rig.hello()["sharing"].isObject());
    }

    void onlyWhereItCanAndMay()
    {
        DeskBrokerRig off; // the switch is off

        UPDRAFT_COMPARE(off.broker->start(off.session()), std::string("no-tray"));

        DeskBrokerRig broken(alone());
        broken.helperProblem = "not installed";

        UPDRAFT_COMPARE(broken.broker->start(broken.session()), std::string("no-helper"));
        REQUIRE(!broken.broker->active());

        DeskBrokerRig silent(alone()); // it never says hello

        UPDRAFT_COMPARE(silent.broker->start(silent.session()), std::string());
        silent.clock += DeskBroker::kOpensWithin + std::chrono::seconds(1);
        UPDRAFT_TRY(silent.results.contains("cmd-1"), 3000);
        UPDRAFT_COMPARE(silent.results["cmd-1"].second, std::string("no-helper"));

        DeskBrokerRig gone(alone()); // it dies after it signed in

        gone.unattended("no-user");
        gone.helperHello("active");
        gone.clock += DeskBroker::kTrayGone + std::chrono::seconds(1);
        UPDRAFT_TRY(gone.results.contains("cmd-1"), 3000);
        UPDRAFT_COMPARE(gone.results["cmd-1"].second, std::string("helper-gone"));
        UPDRAFT_COMPARE(gone.locks, 1);

        auto config = alone();
        config.control = false;
        DeskBrokerRig view(config); // the owner's other switches still count

        UPDRAFT_COMPARE(view.broker->start(view.session()), std::string());

        const Json seen = view.helperHello("active")["offer"];

        REQUIRE(!seen["control"].asBool(true));
        UPDRAFT_COMPARE(seen["why_not_control"].asString(), std::string("control-off"));

        DeskBrokerRig macro(alone()); // a macro is for a desktop somebody left open
        macro.nobody = true;

        UPDRAFT_COMPARE(macro.broker->start(macro.macro()), std::string("no-user"));
    }

    void ctrlAltDelIsForWhoeverControls()
    {
        DeskBrokerRig rig(alone());

        UPDRAFT_COMPARE(rig.broker->start(rig.session()), std::string());
        rig.helperHello("locked");
        REQUIRE(rig.helper("deskAttention", Json::Object()).failed()); // not before the session runs
        rig.helper("deskAnswer", Json().set("allow", true));
        rig.helper("deskSign", Json().set("key", base::Crypto::toBase64(std::string(32, 'h'))));
        rig.helper("deskStarted", Json::Object());
        REQUIRE(rig.helper("deskAttention", Json::Object()).failed()); // they only look so far
        REQUIRE(!rig.helper("deskNow", Json().set("controls", true)).failed());
        REQUIRE(!rig.helper("deskAttention", Json::Object()).failed());
        REQUIRE(!rig.helper("deskNow", Json().set("controls", false)).failed());
        REQUIRE(rig.helper("deskAttention", Json::Object()).failed());
        UPDRAFT_COMPARE(rig.attentions, 1);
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
    }

    // What the fleet is told the screen can't do: only what no setting and no person there could change.
    void saysWhatTheScreenCanNot()
    {
        const auto said = [](const DeskBrokerRig& rig)
        {
            fleet::Abilities out;

            rig.broker->describe(&out);
            return out.toJson().dump();
        };

        const DesktopConfig asks{ true, true, true, true, 60, 60 };

        DeskBrokerRig rig(asks);

        UPDRAFT_COMPARE(said(rig), std::string("{}")); // the app is installed, and may be opened
        rig.window = false;
        UPDRAFT_COMPARE(said(rig), std::string(R"({"desktop":"no-window","macro":"no-window"})"));
        rig.hello(); // started from somewhere else
        UPDRAFT_COMPARE(said(rig), std::string("{}"));
        UPDRAFT_COMPARE(rig.able, 1);
        rig.hello();
        UPDRAFT_COMPARE(rig.able, 1); // the same again is no news
        rig.hello("active", "", "unsupported: no portal");
        UPDRAFT_COMPARE(said(rig), std::string(R"({"macro":"no-screen"})"));
        rig.hello("active", "unsupported: no graphical session", "unsupported: no graphical session");
        UPDRAFT_COMPARE(said(rig), std::string(R"({"desktop":"no-screen","macro":"no-screen"})"));
        UPDRAFT_COMPARE(rig.able, 3);
        rig.hello("active", "allow Updraft in the system's settings", "allow Updraft in the system's settings");
        UPDRAFT_COMPARE(said(rig), std::string("{}")); // a person can change that
        rig.hello("locked", "unsupported: it is locked");
        UPDRAFT_COMPARE(said(rig), std::string("{}")); // it passes
        rig.hello("active", "unsupported: no graphical session");
        rig.clock += std::chrono::minutes(1);
        UPDRAFT_COMPARE(said(rig), std::string("{}")); // whoever signs in next may have another kind of session

        DesktopConfig alone = asks;
        alone.unattended = true;
        DeskBrokerRig server(alone);
        server.window = false;

        UPDRAFT_COMPARE(said(server), std::string(R"({"macro":"no-window"})")); // the helper needs no window
    }

    void eachSystemsLimits()
    {
        using Os = base::Os;

        const auto of = [](Os os)
        {
            return SystemLimits::of(os).toJson().dump();
        };

        UPDRAFT_COMPARE(of(Os::MacOS), std::string("{}"));
        UPDRAFT_COMPARE(of(Os::Linux), std::string("{}"));
        UPDRAFT_COMPARE(of(Os::Windows), std::string(R"({"netboot":"system"})"));

        const fleet::Abilities haiku = SystemLimits::of(Os::Haiku);

        for (const auto a :
        {
            fleet::CommandAction::Netboot, fleet::CommandAction::Vm, fleet::CommandAction::Manage,
            fleet::CommandAction::LocalAccount
        })
        {
            REQUIRE(haiku.lacks(a));
        }

        REQUIRE(!haiku.lacks(fleet::CommandAction::Terminal));
        REQUIRE(!haiku.lacks(fleet::CommandAction::Packages));
    }
};

UPDRAFT_CASE(TstDeskBroker, saysWhatTheScreenCanNot)
UPDRAFT_CASE(TstDeskBroker, eachSystemsLimits)
UPDRAFT_CASE(TstDeskBroker, ownersSettingsDecide)
UPDRAFT_CASE(TstDeskBroker, opensTheAppWhenItIsNotRunning)
UPDRAFT_CASE(TstDeskBroker, trayAppMustBeThereAndAble)
UPDRAFT_CASE(TstDeskBroker, aSessionFromOfferToEnd)
UPDRAFT_CASE(TstDeskBroker, controlIsNarrowedAndWrittenDown)
UPDRAFT_CASE(TstDeskBroker, soundIsNarrowedAndWrittenDown)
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
