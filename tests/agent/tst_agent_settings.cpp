// The settings of an agent as its window sees and changes them: every key the parser knows is somewhere, what is in force is what the agent
// does, and a running agent takes a change over, or goes back when it can't start with it.
#include "updraft/agent/AgentConfig.h"
#include "updraft/agent/CentralSettings.h"
#include "updraft/agent/Enrolment.h"
#include "updraft/agent/OwnFile.h"
#include "updraft/agent/SettingChoices.h"
#include "updraft/agent/SettingValues.h"
#include "updraft/agent/SettingsEndpoint.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Process.h"
#include "updraft/base/Text.h"
#include "updraft/ipc/Client.h"
#include "updraft/settings/LocalSettings.h"
#include "updraft/settings/SettingRows.h"
#include "updraft/settings/SettingShape.h"

#include "Files.h"
#include "RootText.h"
#include "Test.h"
#include "Utility.h"

#include <chrono>
#include <set>
#include <thread>

using namespace updraft;
using namespace updraft::agent;
using namespace updraft::settings;
using base::Fs;
using base::Json;
using base::Process;
using base::Text;
using Do = SettingsEdit::Do;

namespace
{

Json json(const std::string& text)
{
    std::string why;
    const auto o = Json::parse(text, &why);
    REQUIRE_MESSAGE(o, why);
    return *o;
}

std::string read(const std::string& file)
{
    return Fs::readFile(file, 1 << 20).value_or("");
}

// Everything a file can have, none of it as it is by itself.
const char* const kFull =
    R"({"scope":"user","state_dir":"/tmp/updraft-settings-test","root_certificate":")" UPDRAFT_TEST_ROOT R"(",
 "install_mode":"ask","check_interval_minutes":61,"jitter_percent":7,"defer_on_metered":false,"max_bytes_per_sec":1000,"keep_packages":5,"undo_window_hours":3,"host_groups":["lab"],"categories":["role.kiosk"],
 "portal":{"enabled":false},"external_installers":{"enabled":false,"without_grant":true},"self_service":{"health":false,"programs":false,"help":true,"services":["cups"],"admin":{"anna":30}},
 "report":{"url":"https://fleet.example.org/v1/report","label":"Desk 1","state":false,"telemetry":true,"posture":true,"disks":true,"accounts":true,"identify":true,"details":false,"commands":true,"live":true,"install_logs":true,"software":true,"requests":true,"wake":{"network":"office"}},
 "os_packages":{"enabled":false,"remove":false,"timeout_minutes":31,"manager":"brew","upgrade":true},"guest_tools":{"auto":true},"scripts":{"enabled":true,"interpreters":["python3"],"max_output_kib":7},
 "terminal":{"enabled":true,"max_minutes":61,"shell":"/bin/sh"},"log":{"level":"info"},"manage":{"enabled":true,"control":true,"max_minutes":61},
 "desktop":{"enabled":true,"control":true,"macros":true,"ask":false,"hold_input":false,"unattended":true,"max_minutes":61,"max_fps":30},"restart":{"enabled":true,"defer_hours":1,"warn_minutes":11},
 "messages":{"enabled":false},"accounts":{"enabled":true},"automation":{"enabled":true},"self_update":{"enabled":false},"wake":{"send":true},"os_updates":{"enabled":true,"timeout_minutes":61,"hold":true,"max_hold_days":3},
 "downloads":{"enabled":true,"max_gib":3,"hosts":["a.example.org"],"dir":"/tmp/d"},"collect":{"enabled":true,"max_kib":100},
 "vms":{"enabled":true,"max_vms":2,"max_memory_mib":1024,"max_disk_gib":5,"max_cpus":2,"max_snapshots":1,"max_snapshot_gib":2,"pictures":true,"copy_any":true,"hypervisors":["libvirt"],"dir":"/tmp/v",
        "vmcli":"/x/vmcli","vmrun":"/x/vmrun","virsh":"/x/virsh","qemu_img":"/x/qemu-img","powershell":"/x/ps","tart":"/x/tart","qemu":"/x/qemu","vboxmanage":"/x/vb"},
 "source":{"kind":"https","url":"https://u.example.org/","authorization":"Bearer x"},"policy_repo":"a/b","policy_ref":"dev","policy_path":"p.json","min_policy_serial":4,"github_token":"t",
 "netboot":{"enabled":true,"dhcp":"dnsmasq","interface":"en7","address":"10.0.0.1","serve_as":"10.1.0.1","netmask":"255.255.0.0","dhcp_range":["10.0.0.5","10.0.0.9"],"router":"10.0.0.2","dns":["1.1.1.1"],"lease_minutes":5,"http_port":81,
            "ipxe":{"efi":{"name":"ipxe.efi","sha256":"0000000000000000000000000000000000000000000000000000000000000000"}},"dnsmasq":"/x/dnsmasq","work_dir":"/tmp/n","report_clients":true},
 "system":{"apply":"keep"},"ipc_name":"/tmp/x.sock","platform":"linux-x64"})";

std::set<std::string> knownWords()
{
    std::set<std::string> all{ "root", "kept" };
    const auto add = [&all](const std::string& path)
    {
        for (const std::string& w : Text::split(path, '.'))
        {
            all.insert(w);
        }
    };

    for (const auto* e : LocalSettings::all())
    {
        add(e->path);
    }

    for (const auto& h : LocalSettings::hidden())
    {
        add(h.path);
    }

    for (const std::string& path : SettingShape::paths())
    {
        for (const SettingPart& p : SettingShape::of(path)->parts)
        {
            add(p.key);
        }
    }

    return all;
}

// A real updraftd in a folder of its own.
class Running
{
public:
    explicit Running(const std::string& more = "")
    {
        REQUIRE(Fs::makeDirs(state));
        REQUIRE(Fs::writeFileAtomic(
            file,
            json(R"({"scope":"user","root_certificate":")" UPDRAFT_TEST_ROOT
                 R"(","source":{"kind":"file","url":""},"products":[])" +
                 more + "}")
                .set("source",
                     Json()
                         .set("kind", "https")
                         .set("url", (dir.path().front() == '/' ? "file://" : "file:///") + dir.path() + "/none"))
                .set("state_dir", state)
                .set("ipc_name", pipe)
                .set("proxy", "none")
                .dump(2),
            Fs::Access::Private));
        thread = std::thread(
            [this]
            {
                Process::Options o;
                o.timeoutMs = 60000;
                o.cancelled = [this]
                {
                    return over.load();
                };

                Process::run(UPDRAFTD_EXE, { "--config", file }, o);
            });
        REQUIRE(answers(
            [](const Json&)
            {
                return true;
            }));
    }

    ~Running()
    {
        over = true;
        thread.join();
    }

    // Asks until the answer is as wanted: the agent starts again in between.
    bool answers(const std::function<bool(const Json&)>& good, const std::string& method = "settings",
                 const std::string& socket = "-settings")
    {
        const auto end = std::chrono::steady_clock::now() + std::chrono::seconds(20);
        while (std::chrono::steady_clock::now() < end)
        {
            ipc::Client c;
            std::string why;
            if (c.connect(pipe + socket, 1000, &why))
            {
                const auto r = c.call(method);
                last = r.result;

                if (!r.failed() && good(r.result))
                {
                    return true;
                }
            }

            std::this_thread::sleep_for(std::chrono::milliseconds(100));
        }

        return false;
    }

    SettingRows rows()
    {
        REQUIRE(answers(
            [](const Json&)
            {
                return true;
            }));
        const auto r = SettingRows::fromJson(last["settings"]);
        REQUIRE(r);
        return *r;
    }

    Process::Outcome change(const SettingsEdit& e, const std::string& hash = "")
    {
        REQUIRE(Fs::writeFileAtomic(dir.path() + "/changes", e.dump(), Fs::Access::Private));
        return Process::run(UPDRAFTD_EXE,
        {
            "settings-apply", "--config", file, "--changes", dir.path() + "/changes", "--sha256",
            hash.empty() ? base::Crypto::sha256Hex(e.dump()) : hash
        });
    }

    test::TempDir dir;
#ifdef _WIN32
    std::string pipe = "updraft-tst-settings-" + std::to_string(test::Sys::pid()); // a name, not a file
#else
    std::string pipe = dir.path() + "/a";
#endif
    std::string file = dir.path() + "/agent.json", state = dir.path() + "/state";
    std::atomic<bool> over{ false };
    std::thread thread;
    Json last;
};

} // namespace

class TstAgentSettings
{
public:
    // A key somebody adds to the parser alone would be one that nobody can set without an editor.
    void everyKeyOfTheParserIsSomewhere()
    {
        const auto known = knownWords();
        for (const char* file :
        {
            "libs/agent/src/AgentConfig.cpp", "libs/agent/src/NetbootConfig.cpp", "libs/agent/src/NearbyConfig.cpp",
            "libs/boot_net/src/BootNetwork.cpp"
        })
        {
            std::string text = read(std::string(UPDRAFT_SOURCE_DIR "/") + file);
            REQUIRE(!text.empty());

            for (std::size_t at = 0; (at = text.find("[\"", at)) != std::string::npos; at += 2)
            {
                const std::string key = text.substr(at + 2, text.find('"', at + 2) - at - 2);
                CHECK_MESSAGE(known.contains(key), (std::string(file) + ": " + key));
            }
        }

        for (const auto* e : LocalSettings::all())
        {
            if (std::string(e->path) != "applications")
            {
                CHECK_MESSAGE(SettingValues::known(e->path), e->path);
            }
        }
    }

    void whatIsInForceIsWhatTheFileSays()
    {
        std::string why;
        const Json full = json(kFull);
        const auto c = AgentConfig::fromJson(full.dump(), &why),
                   bare = AgentConfig::fromJson(
                       json(R"({"root_certificate":")" UPDRAFT_TEST_ROOT R"(","policy_repo":"x/y"})").dump(), &why);
        REQUIRE_MESSAGE((c && bare), why);
        int seen = 0;

        for (const auto* e : LocalSettings::all())
        {
            const Json said = SettingsSchema::at(full, e->path), does = SettingValues::at(*c, e->path);

            if (does.isNull())
            {
                continue;
            }

            ++seen;
            CHECK_MESSAGE(!said.isNull(), e->path);
            CHECK_MESSAGE(does == said, (std::string(e->path) + ": " + does.dump() + " is not " + said.dump()));

            // So that no two can be mixed up. These two are as they are because of another one in the file.
            const bool follows = std::string(e->path) == "report.details" || std::string(e->path) == "netboot.dhcp";
            if (!follows)
            {
                CHECK_MESSAGE(SettingValues::at(*bare, e->path) != does, e->path);
            }

            const Json standard = SettingValues::at(*bare, e->path);
            if (!standard.isNull() && !*(LocalSettings::find(e->path) ? LocalSettings::find(e->path)->fixed : ""))
            {
                CHECK_MESSAGE(LocalSettings::problem(e->path, standard).empty(),
                              LocalSettings::problem(e->path, standard));
            }
        }

        REQUIRE(seen > 100);
    }

    void aChangeIsCheckedAndWritten()
    {
        test::TempDir dir;
        const std::string file = dir.path() + "/agent.json";
        const Json own =
            json(R"({"scope":"user","root_certificate":")" UPDRAFT_TEST_ROOT R"(","policy_repo":"x/y","products":[]})")
                .set("state_dir", dir.path());
        REQUIRE(Fs::writeFileAtomic(file, own.dump(), Fs::Access::Private));
        const auto edit = [&](std::vector<SettingsEdit::Change> c)
        {
            return SettingsEdit{ OwnSettings::version(own), std::move(c) };
        };

        REQUIRE(OwnFile::check(file, edit({ { Do::Set, "report.telemetry", true } })).find("report.url") !=
                std::string::npos); // no fleet
        REQUIRE(OwnFile::check(file, edit({ { Do::Set, "wake.send", true } })).find("report.commands") !=
                std::string::npos); // they only fit together
        REQUIRE(OwnFile::check(file, edit({ { Do::Set, "scripts.enabled", true } })).empty());
        REQUIRE(json(read(file)) == own);
        REQUIRE(OwnFile::apply(
                    file, edit({ { Do::Set, "scripts.enabled", true }, { Do::Keep, "scripts.enabled", {} } })) == "");
        const Json now = json(read(file));
        REQUIRE((now["scripts"]["enabled"] == Json(true) && now["locks"][0] == Json("scripts.enabled")));
        REQUIRE(
            base::Text::contains(OwnFile::apply(file, edit({ { Do::Clear, "scripts.enabled", {} } })), "meanwhile"));
    }

    void aRunningAgentTakesItOver()
    {
        Running a(R"(,"scripts":{"enabled":false})");
        const auto rows = a.rows();
        REQUIRE(rows.find("scripts.enabled")->source == SettingRow::Source::Here);
        REQUIRE(rows.find("terminal.enabled")->value == Json(false));

        const SettingsEdit e
        {
            rows.version,
            {
                { Do::Set, "scripts.enabled", true },
                { Do::Set, "github_token", "very-secret" }
            }
        };

        REQUIRE(a.change(e, std::string(64, '0')).exitCode == OwnFile::Refused);
        const auto done = a.change(e);
        REQUIRE_MESSAGE(done.exitCode == 0, done.output);
        REQUIRE(a.change(e).exitCode == OwnFile::Stale);
        REQUIRE(a.answers(
            [](const Json& v)
            {
                const auto r = SettingRows::fromJson(v["settings"]);
                return !v["waiting"].asBool() && r->find("scripts.enabled")->value == Json(true) &&
                       r->find("github_token")->value == LocalSettings::kept();
            }));
        REQUIRE(a.answers(
            [](const Json& v)
            {
                return Text::contains(
                    v.dump(),
                    "settings changed on this computer: Scripts: Allowed, Where updates come from: GitHub token");
            },
            "history", ""));
        REQUIRE(!Text::contains(a.last.dump(), "very-secret"));
    }

    void whatTheAgentCannotStartWithIsTakenBack()
    {
        Running a;
        const std::string before = read(a.file);
        REQUIRE(Fs::writeFileAtomic(a.file, json(before).set("install_mode", "never").dump(2))); // by hand
        REQUIRE(OwnFile::tell(a.file));
        REQUIRE(a.answers(
            [](const Json& v)
            {
                return Text::contains(v["undone"].asString(), "install_mode");
            }));
        REQUIRE(read(a.file) == before);
    }

    void choicesAreThisComputers()
    {
        const Json all = SettingChoices::here();

        for (const char* path :
        {
            "self_service.services", "self_service.admin", "netboot.interface", "netboot.address", "terminal.shell",
            "os_packages.manager"
        })
        {
            REQUIRE_MESSAGE((LocalSettings::any(path) && all[path].isArray()), path);
        }

#ifndef _WIN32
        REQUIRE(all["terminal.shell"].size() > 0);
#endif
    }

    void theWindowsRequestToJoinIsChecked()
    {
        test::TempDir dir;
        const std::string file = dir.path() + "/request",
                          text = R"({"server":"https://f.example.org","root":"pem","code":"A-B"})";
        REQUIRE(Fs::writeFileAtomic(file, text, Fs::Access::Private));
        std::string why;
        Enrolment::Request r;
        REQUIRE((!Enrolment::read(file, std::string(64, '0'), &r, &why) && r.server.empty()));
        REQUIRE((Enrolment::read(file, base::Crypto::sha256Hex(text), &r, &why) &&
                 r.server == "https://f.example.org" && r.root == "pem" && r.code == "A-B"));
        r.config = dir.path() + "/agent.json";
        REQUIRE((!Enrolment::prepare(r, &why) && Text::contains(why, "root certificate") && !Fs::existsAny(r.config)));
        REQUIRE(Fs::writeFileAtomic(file, "{}", Fs::Access::Private));
        REQUIRE(!Enrolment::read(file, base::Crypto::sha256Hex("{}"), &r, &why));
    }

    void localChangesDoNotCountAsStarts()
    {
        test::TempDir dir;
        const std::string file = dir.path() + "/agent.json", kept = dir.path() + CentralSettings::kFile;
        REQUIRE(Fs::writeFileAtomic(
            file,
            json(R"({"scope":"user","root_certificate":")" UPDRAFT_TEST_ROOT R"(","policy_repo":"x/y","products":[]})")
                .set("state_dir", dir.path())
                .dump(),
            Fs::Access::Private));
        SettingsKeeper k;
        k.offer({ SettingsSchema::Part::Everyday, 1, "m", {}, json(R"({"keep_packages":9})") });
        REQUIRE(k.onTrial());
        REQUIRE(Fs::writeFileAtomic(kept, k.dump()));
        std::string why;
        const CentralSettings::Log quiet = [](const std::string&, const std::string&) {};

        for (int i = 0; i < 2 * SettingsKeeper::kStarts; ++i)
        {
            REQUIRE(CentralSettings::again(file, &why, quiet)->keepPackages == 9);
        }

        for (int i = 0; i < 2 * SettingsKeeper::kStarts; ++i)
        {
            CentralSettings::load(file, &why, quiet);
        }

        REQUIRE(CentralSettings::again(file, &why, quiet)->keepPackages != 9);
    }
};

UPDRAFT_CASE(TstAgentSettings, everyKeyOfTheParserIsSomewhere)
UPDRAFT_CASE(TstAgentSettings, whatIsInForceIsWhatTheFileSays)
UPDRAFT_CASE(TstAgentSettings, aChangeIsCheckedAndWritten)
UPDRAFT_CASE(TstAgentSettings, aRunningAgentTakesItOver)
UPDRAFT_CASE(TstAgentSettings, whatTheAgentCannotStartWithIsTakenBack)
UPDRAFT_CASE(TstAgentSettings, choicesAreThisComputers)
UPDRAFT_CASE(TstAgentSettings, theWindowsRequestToJoinIsChecked)
UPDRAFT_CASE(TstAgentSettings, localChangesDoNotCountAsStarts)
