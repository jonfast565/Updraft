// Keeping the operating system as set: what is put back and what is left alone, services and files, and when new
// settings count as proven.
#include "Computer.h"
#include "Rack.h"
#include "SlowServer.h"
#include "support/File.h"
#include "support/Joined.h"
#include "support/RootText.h"
#include "support/TempDir.h"
#include "support/Test.h"
#include "SystemKeeperBench.h"
#include "TablePart.h"
#include "updraft/agent/AgentEngine.h"
#include "updraft/agent/AgentIo.h"
#include "updraft/agent/CentralSettings.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Text.h"
#include "updraft/io/EventLoop.h"
#include "updraft/machine_care/FilePart.h"
#include "updraft/machine_care/ServicePart.h"
#include "updraft/uds/Files.h"

#include <algorithm>
#include <chrono>

using namespace updraft;
using namespace updraft::agent;
using base::Fs;
using base::Json;
using base::Text;
using manage::ServiceState;
using Is = SystemState::Is;
using Kind = SystemItem::Kind;

namespace
{

std::string motd(const std::string& text, const std::string& path = "/etc/motd", const std::string& name = "motd",
                 const std::string& apply = "keep")
{
    return R"({"apply":")" + apply + R"(","files":{")" + name + R"(":{"system":"linux","path":")" + path +
           R"(","text":")" + text + R"("}}})";
}

const std::string kNothing = R"({"apply":"keep"})";
const std::string kOff = R"({"apply":"off"})";
// The usual scratch folders have our name, and what has our name is left alone.
const std::string kPlain = Fs::utf8(std::filesystem::temp_directory_path()) + "/keeper-XXXXXX";

}

class TstSystemKeeper
{
public:
    void itIsSetAndPutBack()
    {
        SystemKeeperBench bench;
        bench.c.has["/etc/motd"] = "old";

        UPDRAFT_COMPARE(bench.is(bench.pass(motd("new")), "file:motd"), std::string("in-place"));
        UPDRAFT_COMPARE(bench.changes(), std::string("file:motd set"));
        bench.pass(motd("new"));
        REQUIRE((bench.said.empty() && bench.c.changes == 1));
        bench.c.has["/etc/motd"] = "by hand";
        bench.pass(motd("new"));
        UPDRAFT_COMPARE(bench.changes(), std::string("file:motd put-back"));
        bench.pass(motd("newer"));
        UPDRAFT_COMPARE(bench.changes(), std::string("file:motd set"));
        bench.pass(kNothing); // and the value from before all of this comes back
        UPDRAFT_COMPARE(bench.changes(), std::string("file:motd taken-back"));
        UPDRAFT_COMPARE(bench.c.has["/etc/motd"], std::string("old"));
        bench.pass(motd("new", "/etc/new"));
        bench.pass(kNothing);
        REQUIRE(!bench.c.has.contains("/etc/new")); // which was that there was none
    }

    void whatSomebodyElseMadeOfItStays()
    {
        SystemKeeperBench bench;
        bench.c.has["/etc/motd"] = "old";

        bench.pass(motd("new"));
        bench.c.has["/etc/motd"] = "by hand";
        bench.pass(kNothing);
        UPDRAFT_COMPARE(bench.c.has["/etc/motd"], std::string("by hand"));
        REQUIRE(bench.said.empty());

        // it was as wished before anybody asked: nothing was changed, so nothing is taken back
        bench.pass(motd("by hand"));
        bench.pass(kNothing);
        UPDRAFT_COMPARE(bench.c.has["/etc/motd"], std::string("by hand"));
    }

    void watchingAndOffChangeNothing()
    {
        SystemKeeperBench bench;

        UPDRAFT_COMPARE(bench.is(bench.pass(motd("new", "/etc/motd", "motd", "watch")), "file:motd"),
                        std::string("differs"));
        REQUIRE((bench.c.changes == 0 && !Fs::existsAny(bench.file())));
        bench.pass(motd("new"));
        bench.pass(R"({"apply":"watch"})");
        REQUIRE(bench.pass(kOff).empty());
        UPDRAFT_COMPARE(bench.c.has["/etc/motd"], std::string("new")); // turning it off changes nothing back
        UPDRAFT_COMPARE(
            bench.is(bench.pass(R"({"apply":"keep","files":{"x":{"system":"windows","path":"C:\\a\\b","text":""}}})"),
                     "file:x"),
            std::string("(nothing)"));
    }

    void anotherPathOrAnotherName()
    {
        SystemKeeperBench bench;
        bench.c.has["/a"] = "old a";

        bench.pass(motd("new", "/a"));
        bench.pass(motd("new", "/b")); // the same name for another file
        REQUIRE((bench.c.has["/a"] == "old a" && bench.c.has["/b"] == "new"));

        const int changes = bench.c.changes;

        bench.pass(motd("new", "/b", "other")); // another name for the same file
        UPDRAFT_COMPARE(bench.c.changes, changes);
        bench.pass(kNothing);
        REQUIRE(!bench.c.has.contains("/b"));
    }

    void theServerCannotLoosen()
    {
        SystemKeeperBench bench;

        bench.c.has =
        {
            {
                "firewall",
                "off"
            },
            {
                "screen_lock",
                "0"
            }
        };

        bench.pass(R"({"apply":"keep","firewall":"on","screen_lock":"5"})");
        REQUIRE((bench.c.has["firewall"] == "on" && bench.c.has["screen_lock"] == "5"));

        for (const char* looser :
        {
            R"({"apply":"keep"})", R"({"apply":"keep","firewall":"leave","screen_lock":"60"})", R"({"apply":"watch"})",
            R"({"apply":"off"})", R"({"apply":"keep"})"
        })
        {
            for (const bool trial : { true, false })
            {
                bench.pass(looser, trial);
            }

            REQUIRE_MESSAGE((bench.c.has["firewall"] == "on" && bench.c.has["screen_lock"] == "5"), looser);
        }

        bench.pass(
            // what is wished for as well isn't given back
            R"({"apply":"keep","firewall":"on","give_back":["firewall","screen_lock"]})");
        REQUIRE((bench.c.has["firewall"] == "on" && bench.c.has["screen_lock"] == "0"));
        bench.pass(R"({"apply":"keep","give_back":["firewall"]})", true);
        UPDRAFT_COMPARE(bench.c.has["firewall"], std::string("on")); // not while the settings are on trial
        bench.pass(R"({"apply":"keep","give_back":["firewall"]})");
        UPDRAFT_COMPARE(bench.c.has["firewall"], std::string("off"));
        UPDRAFT_COMPARE(bench.changes(), std::string("firewall given-back"));
    }

    void theOwnersLockEndsTheKeeping()
    {
        SystemKeeperBench bench;
        bench.c.has["/etc/motd"] = "old";

        bench.pass(motd("new"));
        bench.locked = SystemKeeper::locked({ "system.files" });
        REQUIRE((bench.locked == std::set<Kind>{ Kind::File } && SystemKeeper::locked({ "system" }).size() == 7));
        bench.pass(kNothing);
        UPDRAFT_COMPARE(bench.c.has["/etc/motd"], std::string("new"));
    }

    void itDoesNotFightForEver()
    {
        SystemKeeperBench bench;

        bench.pass(motd("new"));

        for (int i = 0; i < SystemRecord::kFights; ++i)
        {
            bench.c.has["/etc/motd"] = "by a tool";
            UPDRAFT_COMPARE(bench.is(bench.pass(motd("new")), "file:motd"), std::string("in-place"));
        }

        bench.c.has["/etc/motd"] = "by a tool";
        UPDRAFT_COMPARE(bench.is(bench.pass(motd("new")), "file:motd"), std::string("changed-back"));
        UPDRAFT_COMPARE(bench.changes(), std::string("file:motd failed changed-back"));
        UPDRAFT_COMPARE(bench.is(bench.pass(motd("new")), "file:motd"), std::string("changed-back"));
        REQUIRE((bench.said.empty() && bench.c.has["/etc/motd"] == "by a tool"));
        bench.now += SystemRecord::kDay;
        UPDRAFT_COMPARE(bench.is(bench.pass(motd("new")), "file:motd"), std::string("in-place"));
    }

    void whatFailsIsSaidAndTriedAgain()
    {
        SystemKeeperBench bench;
        bench.c.trouble = "disk full";
        auto s = bench.pass(motd("new"));

        REQUIRE((s["file:motd"].is == Is::Failed && s["file:motd"].why == "disk full"));
        bench.c.trouble.clear();
        UPDRAFT_COMPARE(bench.is(bench.pass(motd("new")), "file:motd"), std::string("failed")); // not every half hour
        bench.now += SystemKeeper::kRetry;
        UPDRAFT_COMPARE(bench.is(bench.pass(motd("new")), "file:motd"), std::string("in-place"));
        bench.c.ignores = true; // only what was read back counts
        UPDRAFT_COMPARE(bench.is(bench.pass(motd("newer")), "file:motd"), std::string("failed"));
        bench.c.ignores = false;
        bench.pass(kNothing);
        REQUIRE(!bench.c.has.contains("/etc/motd"));
    }

    void theValueFromBeforeIsOnTheDiskFirst()
    {
        SystemKeeperBench bench;
        bench.c.has["/etc/motd"] = "old";
        std::string then;

        bench.c.beforeChange = [&]
        {
            then = SlowServer::read(bench.file());
            throw 1;
        }; // the power goes

        bool gone = false;

        try
        {
            bench.pass(motd("new"));
        }
        catch (int)
        {
            gone = true;
        }

        REQUIRE((gone && Text::contains(then, "\"old\"")));
        bench.c.beforeChange = {};
        bench.c.has["/etc/motd"] = "new"; // the change was made, and nobody wrote that down
        bench.pass(kNothing);
        UPDRAFT_COMPARE(bench.c.has["/etc/motd"], std::string("old"));

        SystemKeeperBench full; // where nothing can be written nothing is changed
        full.folder = "/a-file";

        REQUIRE(Fs::writeFileAtomic(full.dir.path() + full.folder, "no folder"));

        auto pass = full.pass(motd("new"));

        REQUIRE_MESSAGE((pass["file:motd"].why == "not-written-down" && full.c.changes == 0), pass["file:motd"].why);

        SystemKeeperBench damaged; // nor where the record can't be read

        REQUIRE(Fs::makeDirs(damaged.file()));
        pass = damaged.pass(motd("new"));
        REQUIRE_MESSAGE((pass["file:motd"].why == "record-damaged" && damaged.c.changes == 0), pass["file:motd"].why);
    }

    // An entry gets another path while the file of the old one can't be given back: the two are never mixed up.
    void anotherThingUnderTheSameName()
    {
        SystemKeeperBench bench;

        bench.c.has =
        {
            {
                "/etc/a",
                "a before"
            },
            {
                "/etc/b",
                "b before"
            }
        };

        bench.pass(motd("new", "/etc/a"));
        bench.c.trouble = "disk full";

        const auto out = bench.pass(motd("new", "/etc/b"));

        REQUIRE((bench.is(out, "file:motd") == "failed" && out.at("file:motd").why == "other-first" &&
                 bench.c.has["/etc/b"] == "b before"));
        bench.c.trouble.clear();
        bench.pass(motd("new", "/etc/b"));
        REQUIRE((bench.c.has["/etc/a"] == "a before" && bench.c.has["/etc/b"] == "new"));
        bench.locked = { Kind::File }; // the owner has one of this name for something else
        bench.pass(motd("mine", "/etc/a"));
        REQUIRE((bench.c.has["/etc/a"] == "mine" && bench.c.has["/etc/b"] == "new"));
        bench.locked.clear();
        bench.pass(kNothing);
        REQUIRE((bench.c.has["/etc/a"] == "a before" && bench.c.has["/etc/b"] == "new"));
    }

    // Without the record nobody knows what was there before: nothing is changed, and nothing that was put away is
    // thrown away.
    void aDamagedRecordStopsEverything()
    {
        SystemKeeperBench bench;
        bench.c.has["/etc/motd"] = "old";

        bench.pass(motd("new"));

        const std::string good = SlowServer::read(bench.file());

        for (const std::string& bad :
             { std::string("{"), good.substr(0, good.size() / 2), std::string(R"({"entries":{"file:motd":5}})") })
        {
            REQUIRE(Fs::writeFileAtomic(bench.file(), bad));

            const int changes = bench.c.changes;
            const auto out = bench.pass(motd("newer"));

            REQUIRE((bench.is(out, "file:motd") == "unknown" && bench.c.changes == changes &&
                     SlowServer::read(bench.file()) == bad));
            REQUIRE((SystemKeeper::confirm(SystemRecordFile::at(bench.file())) &&
                     SlowServer::read(bench.file()) == bad)); // other settings can still be proven
        }

        REQUIRE(Fs::writeFileAtomic(bench.file(), good));
        bench.pass(kNothing);
        UPDRAFT_COMPARE(bench.c.has["/etc/motd"], std::string("old"));
    }

    // What failed is undone as soon as it can be read, and not forgotten because it couldn't.
    void anUnreadableOneIsUndoneLater()
    {
        SystemKeeperBench bench;
        bench.c.has["/etc/motd"] = "old";

        bench.pass(motd("new"), true);
        bench.c.blind = true;
        bench.pass(kNothing);
        bench.c.blind = false;
        UPDRAFT_COMPARE(bench.c.has["/etc/motd"], std::string("new"));
        bench.pass(kNothing);
        UPDRAFT_COMPARE(bench.c.has["/etc/motd"], std::string("old"));
    }

    void settingsThatFailTheirTrialAreUndone()
    {
        const std::string first =
            R"({"apply":"keep","screen_lock":"10","files":{"motd":{"system":"linux","path":"/etc/motd","text":"one"}}})";
        const std::string second =
            R"({"apply":"keep","firewall":"on","screen_lock":"5","files":{"motd":{"system":"linux","path":"/etc/motd","text":"two"}}})";

        for (const std::string& after : { first, kOff })
        {
            SystemKeeperBench bench;

            bench.c.has =
            {
                {
                    "/etc/motd",
                    "old"
                },
                {
                    "screen_lock",
                    "0"
                },
                {
                    "firewall",
                    "off"
                }
            };

            bench.pass(first, true);
            REQUIRE(SystemKeeper::confirm(SystemRecordFile::at(bench.file())));
            bench.pass(second, true);
            bench.pass(second, true); // it started twice
            REQUIRE((bench.c.has["firewall"] == "on" && bench.c.has["screen_lock"] == "5" &&
                     bench.c.has["/etc/motd"] == "two"));
            bench.pass(after); // the settings from before are back, and nobody confirmed the others
            REQUIRE_MESSAGE((bench.c.has["firewall"] == "off" && bench.c.has["screen_lock"] == "10" &&
                             bench.c.has["/etc/motd"] == "one"),
                            bench.changes());
            bench.pass(kNothing);
            REQUIRE((bench.c.has["/etc/motd"] == "old" && bench.c.has["screen_lock"] == "10"));
        }

        SystemKeeperBench bench; // confirmed: a later one can't be passed off as a failure
        bench.c.has["firewall"] = "off";

        bench.pass(second, true);
        REQUIRE(SystemKeeper::confirm(SystemRecordFile::at(bench.file())));
        bench.pass(kNothing);
        UPDRAFT_COMPARE(bench.c.has["firewall"], std::string("on"));
    }

    void servicesAsTheyAreToBe()
    {
        Rack rack;
        ServicePart part(rack.services());

        const auto is = [&](const std::string& name, bool running)
        {
            return std::string(SystemState::word(part.look(TablePart::service(name, running)).state.is));
        };

        REQUIRE((is("nginx", true) == "in-place" && is("nginx.service", false) == "differs" &&
                 is("cups", false) == "in-place" && is("dbus", false) == "impossible"));
        REQUIRE((is("none", false) == "in-place" && is("none", true) == "impossible"));

        const Json before = part.look(TablePart::service("nginx", false)).now;

        REQUIRE(part.apply(TablePart::service("nginx", false), before).ok);
        UPDRAFT_COMPARE(Text::join(rack.told, "; "), std::string("disable nginx.service; stop nginx.service"));
        UPDRAFT_COMPARE(is("nginx", false), std::string("in-place"));
        rack.told.clear();
        REQUIRE(part.restore(TablePart::service("nginx", false), before).ok);
        UPDRAFT_COMPARE(Text::join(rack.told, "; "), std::string("enable nginx.service; start nginx.service"));
        rack.all[0].state = ServiceState::Busy;

        ServicePart later(rack.services());

        UPDRAFT_COMPARE(std::string(SystemState::word(later.look(TablePart::service("nginx", true)).state.is)),
                        std::string("unknown"));
    }

    void filesAsTheyAreToBe()
    {
        test::TempDir dir(kPlain);
        Rack rack;
        const std::string root = Fs::utf8(std::filesystem::weakly_canonical(Fs::path(dir.path())));
        const std::string store = root + "/kept";
        const std::string path = root + "/etc/app.conf";

        const auto part = [&]
        {
            return FilePart(store, { root + "/own", root + "/agent.json" }, rack.services());
        };

        SystemItem item;
        item.kind = Kind::File;
        item.path = path;
        item.text = "new\n";
        item.service = "nginx";
        FilePart filePart = part();

        REQUIRE((filePart.look(item).state.is == Is::Differs && filePart.look(item).now.isNull()));
        REQUIRE(filePart.apply(item, Json()).ok); // with its folder
        REQUIRE((SlowServer::read(path) == "new\n" && rack.told.back() == "restart nginx.service"));
        REQUIRE(filePart.restore(item, Json()).ok);
        REQUIRE(!Fs::existsAny(path));

        REQUIRE(Fs::writeFileAtomic(path, "old", Fs::Access::Private));

        const Json before = filePart.look(item).now;

        REQUIRE((filePart.keep(item, before).ok && filePart.apply(item, before).ok));
#ifndef _WIN32
        UPDRAFT_COMPARE(uds::Files::modeOf(path), 0600); // it keeps its rights
        item.readers = SystemItem::Readers::Everyone;
        REQUIRE(filePart.look(item).state.is == Is::Differs);

        const auto restarts = rack.told.size();

        REQUIRE((filePart.apply(item, filePart.look(item).now).ok &&
                 rack.told.size() == restarts)); // nothing in it changed
        UPDRAFT_COMPARE(uds::Files::modeOf(path), 0644);
        item.readers = SystemItem::Readers::Admins;
        REQUIRE((filePart.apply(item, filePart.look(item).now).ok && uds::Files::modeOf(path) == 0600 &&
                 filePart.look(item).state.is == Is::InPlace));
#endif
        filePart.tidy({ before });
        REQUIRE((filePart.restore(item, before).ok && SlowServer::read(path) == "old"));
        filePart.tidy({});
        REQUIRE(!filePart.restore(item, before).ok); // it was thrown away: then ours stays
        UPDRAFT_COMPARE(SlowServer::read(path), std::string("old"));

        rack.trouble = "did-not-stay"; // the service doesn't like the file
        REQUIRE(filePart.keep(item, before).ok);

        const auto done = filePart.apply(item, before);

        REQUIRE((!done.ok && done.why == "restart: did-not-stay" && SlowServer::read(path) == "old"));
    }

    void filesThatStayAsTheyAre()
    {
        test::TempDir dir(kPlain);
        Rack rack;
        const std::string root = Fs::utf8(std::filesystem::weakly_canonical(Fs::path(dir.path())));
        FilePart part(root + "/kept", { root + "/own", root + "/agent.json" }, rack.services());

        const auto why = [&](const std::string& path)
        {
            SystemItem item;
            item.kind = Kind::File;
            item.path = root + path;
            const auto state = part.look(item).state;

            return std::string(SystemState::word(state.is)) + " " + state.why;
        };

        REQUIRE((Fs::makeDirs(root + "/own") && Fs::makeDirs(root + "/folder")));

        for (const char* own :
        {
            "/own/settings.json", "/agent.json", "/updraftd.service", "/Updraft/trust.json", "/com.updraft.agent.plist"
        })
        {
            UPDRAFT_COMPARE(why(own), std::string("impossible own-file"));
        }

        UPDRAFT_COMPARE(why("/folder"), std::string("impossible no-file"));
        REQUIRE(Fs::writeFileAtomic(root + "/large", std::string(FilePart::kMost + 1, 'x')));
        UPDRAFT_COMPARE(why("/large"), std::string("impossible too-large"));
#ifndef _WIN32
        std::filesystem::create_symlink(root + "/large", root + "/link");
        std::filesystem::create_directory_symlink(root + "/own", root + "/way");
        UPDRAFT_COMPARE(why("/link"), std::string("impossible a-link"));
        UPDRAFT_COMPARE(why("/way/settings.json"), std::string("impossible own-file")); // by its real place
#endif
    }

    // Only the answer to a report that was sent after the system was changed says that the server can still be reached.
    void whatProvesNewSettings()
    {
        test::TempDir dir;
        const std::string state = dir.path() + "/state";
        const std::string config = dir.path() + "/agent.json";
        const std::string machine = MachineKey::idFor(Trust::rootKeyIn(UPDRAFT_TEST_ROOT), "desk");

        test::Joined::in(state, machine, base::Crypto::generateKeyPair());

        const Json own =
            SystemKeeperBench::json(
                R"({"scope":"user","root_certificate":")" UPDRAFT_TEST_ROOT
                R"(","source":{"kind":"https","url":"https://none.example/"},"products":[],"report":{"url":"https://fleet.example/v1/report"}})")
                .set("state_dir", state)
                .set("machine_id", "desk");

        REQUIRE(Fs::writeFileAtomic(config, own.dump(), Fs::Access::Private));

        SettingsKeeper keeper;

        REQUIRE(keeper.offer(
            {
                SettingsSchema::Part::Protected,
                1,
                machine,
                {},
                SystemKeeperBench::json(
                    R"({"system":{"apply":"keep","files":{"motd":{"system":"linux","path":"/etc/motd","text":"new"}}}})")
            }));
        REQUIRE(Fs::writeFileAtomic(state + CentralSettings::kFile, keeper.dump(), Fs::Access::Private));

        std::string why;
        const auto ignoreLine = [](const std::string&, const std::string&) {};
        const auto settings = CentralSettings::load(config, &why, ignoreLine);

        REQUIRE_MESSAGE((settings && settings->systemItems.apply == SystemItems::Apply::Keep), why);

        io::EventLoop loop;
        SlowServer http;
        Computer computer;
        std::atomic<bool> go{ false };
        AgentEngine engine(*settings, AgentIo
        {
            http,
            loop,
            {}
        });

        engine.setSettingsInterval(
            std::chrono::milliseconds(400)); // which asks the server as long as the settings are on trial

        const auto make = [&](const auto& cancelled)
        {
            while (!go && !cancelled())
            {
                std::this_thread::sleep_for(std::chrono::milliseconds(2));
            }

            return SystemKeeper(SystemRecordFile::at(state + SystemRecordFile::kName),
                                { { Kind::File, std::make_shared<TablePart>(computer) } }, "linux", "", cancelled);
        };

        engine.machine().system = make;

        const auto run = [&](const std::function<bool()>& until)
        {
            for (int i = 0; i < 500 && !until(); ++i)
            {
                const auto callback = [&]
                {
                    loop.stop();
                };

                loop.after(std::chrono::milliseconds(10), callback);
                loop.run();
            }

            return until();
        };

        const auto onTrial = [&]
        {
            return SettingsKeeper::parse(SlowServer::read(state + CentralSettings::kFile)).onTrial();
        };

        const auto toUndo = [&]
        {
            return !SystemRecord::parse(SlowServer::read(state + SystemRecordFile::kName))
                        .find("file:motd")
                        ->trial.isNull();
        };

        REQUIRE(engine.start(&why));

        const auto args = [&]
        {
            return http.asked.size() == 1;
        };

        REQUIRE(run(args));
        REQUIRE(http.asked[0].newConnection);
        go = true;

        const auto isFileKept = [&]
        {
            return Text::contains(SlowServer::read(state + SystemRecordFile::kName), "in-place");
        };

        REQUIRE(run(isFileKept));

        auto isPassOver = [n = 0]() mutable
        {
            return ++n > 10;
        };

        run(std::move(isPassOver)); // the pass is over
        UPDRAFT_COMPARE(computer.has["/etc/motd"], std::string("new"));
        http.answer(); // to the one from before
        REQUIRE((onTrial() && toUndo()));

        const auto hasAskedAgain = [&]
        {
            return http.asked.size() == 2;
        };

        REQUIRE(run(hasAskedAgain)); // asked at once

        const Json sent =
            SystemKeeperBench::json(http.asked[1].body); // and told how it stands, without what is in the file

        const auto matches = [](const Json& r)
        {
            return r["type"].asString() == "system";
        };

        const auto it = std::find_if(sent["reports"].array().begin(), sent["reports"].array().end(), matches);

        REQUIRE(it != sent["reports"].array().end());
        UPDRAFT_COMPARE((*it)["report"]["states"].dump(), std::string(R"({"file:motd":{"state":"in-place"}})"));
        REQUIRE(!Text::contains(it->dump(), "/etc/motd"));
        REQUIRE(engine.systemStates().at("file:motd").is == Is::InPlace);
        http.answer();
        REQUIRE((!onTrial() && !toUndo()));
    }
};

UPDRAFT_CASE(TstSystemKeeper, itIsSetAndPutBack)
UPDRAFT_CASE(TstSystemKeeper, whatSomebodyElseMadeOfItStays)
UPDRAFT_CASE(TstSystemKeeper, watchingAndOffChangeNothing)
UPDRAFT_CASE(TstSystemKeeper, anotherPathOrAnotherName)
UPDRAFT_CASE(TstSystemKeeper, theServerCannotLoosen)
UPDRAFT_CASE(TstSystemKeeper, theOwnersLockEndsTheKeeping)
UPDRAFT_CASE(TstSystemKeeper, itDoesNotFightForEver)
UPDRAFT_CASE(TstSystemKeeper, whatFailsIsSaidAndTriedAgain)
UPDRAFT_CASE(TstSystemKeeper, theValueFromBeforeIsOnTheDiskFirst)
UPDRAFT_CASE(TstSystemKeeper, anotherThingUnderTheSameName)
UPDRAFT_CASE(TstSystemKeeper, aDamagedRecordStopsEverything)
UPDRAFT_CASE(TstSystemKeeper, anUnreadableOneIsUndoneLater)
UPDRAFT_CASE(TstSystemKeeper, settingsThatFailTheirTrialAreUndone)
UPDRAFT_CASE(TstSystemKeeper, servicesAsTheyAreToBe)
UPDRAFT_CASE(TstSystemKeeper, filesAsTheyAreToBe)
UPDRAFT_CASE(TstSystemKeeper, filesThatStayAsTheyAre)
UPDRAFT_CASE(TstSystemKeeper, whatProvesNewSettings)
