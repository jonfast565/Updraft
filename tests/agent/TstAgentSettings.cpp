// The settings of an agent as its window sees and changes them: every key the parser knows is somewhere, what is in
// force is what the agent does, and a running agent takes a change over, or goes back when it can't start with it.
#include "AgentSettingsRunning.h"
#include "support/Log.h"
#include "support/RootText.h"
#include "support/TempDir.h"
#include "support/Test.h"
#include "updraft/agent/CentralSettings.h"
#include "updraft/agent/Enrollment.h"
#include "updraft/agent/OwnFile.h"
#include "updraft/agent/SettingChoices.h"
#include "updraft/agent/SettingsEndpoint.h"
#include "updraft/agent/SettingValues.h"
#include "updraft/agent_config/AgentConfig.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Text.h"
#include "updraft/settings/LocalSettings.h"
#include "updraft/settings/OwnSettings.h"
#include "updraft/settings/SettingPart.h"
#include "updraft/settings/SettingRow.h"
#include "updraft/settings/SettingRows.h"
#include "updraft/settings/SettingShape.h"

#include <set>

using namespace updraft;
using namespace updraft::agent;
using namespace updraft::settings;
using base::Fs;
using base::Json;
using base::Text;
using Do = SettingsEdit::Do;

namespace
{

std::string read(const std::string& file)
{
    return Fs::readFile(file, 1 << 20).value_or("");
}

// Everything a file can have, none of it as it is by itself.
const char* const kFull =
    R"({"scope":"user","state_dir":"/tmp/updraft-settings-test","root_certificate":")" UPDRAFT_TEST_ROOT R"(",
 "install_mode":"ask","check_interval_minutes":61,"jitter_percent":7,"defer_on_metered":false,"max_bytes_per_sec":1000,"keep_packages":5,"undo_window_hours":3,"host_groups":["lab"],"categories":["role.kiosk"],
 "portal":{"enabled":false},"external_installers":{"enabled":false,"without_grant":true},"self_service":{"health":false,"programs":false,"help":true,"services":["cups"],"admin":{"anna":30}},
 "report":{"url":"https://fleet.example.org/v1/report","label":"Desk 1","find":false,"state":false,"telemetry":true,"posture":true,"disks":true,"accounts":true,"identify":true,"details":false,"commands":true,"live":true,"install_logs":true,"software":true,"requests":true,"wake":{"network":"office"}},
 "os_packages":{"enabled":false,"remove":false,"timeout_minutes":31,"manager":"brew","upgrade":true},"guest_tools":{"auto":true},"scripts":{"enabled":true,"interpreters":["python3"],"max_output_kib":7},
 "terminal":{"enabled":true,"max_minutes":61,"shell":"/bin/sh"},"log":{"level":"info"},"manage":{"enabled":true,"control":true,"max_minutes":61},
 "files":{"enabled":true,"change":true,"folders":["/srv"],"at_once":3,"max_minutes":61,"max_gib":17},
 "desktop":{"enabled":true,"control":true,"macros":true,"sound":true,"microphone":true,"ask":false,"hold_input":false,"unattended":true,"max_minutes":61,"max_fps":30},"restart":{"enabled":true,"defer_hours":1,"warn_minutes":11},
 "messages":{"enabled":false},"accounts":{"enabled":true},"automation":{"enabled":true,"build_folder":"/srv/builds"},"self_update":{"enabled":false},"wake":{"send":true},"os_updates":{"enabled":true,"timeout_minutes":61,"hold":true,"max_hold_days":3},
 "downloads":{"enabled":true,"max_gib":3,"hosts":["a.example.org"],"dir":"/tmp/d"},"collect":{"enabled":true,"max_kib":100},
 "vms":{"enabled":true,"max_vms":2,"max_memory_mib":1024,"max_disk_gib":5,"max_cpus":2,"max_snapshots":1,"max_snapshot_gib":2,"pictures":true,"copy_any":true,"manage_others":true,"proxmox":{"url":"https://h:8006","node":"n","storage":"s","token":"a@pve!b=00000000-0000-0000-0000-000000000000"},"hypervisors":["libvirt"],"pools":{"linux":{"hypervisor":"proxmox","template":"t","network":"n","waiting":1,"at_once":2,"cpus":2,"memory_mib":4096,"max_minutes":60,"github":{"organization":"o","runner_group":"g","labels":["l"]}}},"dir":"/tmp/v",
        "vmcli":"/x/vmcli","vmrun":"/x/vmrun","virsh":"/x/virsh","qemu_img":"/x/qemu-img","powershell":"/x/ps","tart":"/x/tart","qemu":"/x/qemu","vboxmanage":"/x/vb"},
 "source":{"kind":"https","url":"https://u.example.org/","authorization":"Bearer x"},"policy_repo":"a/b","policy_ref":"dev","policy_path":"p.json","min_policy_serial":4,"github_token":"t",
 "netboot":{"enabled":true,"dhcp":"dnsmasq","interface":"en7","address":"10.0.0.1","serve_as":"10.1.0.1","netmask":"255.255.0.0","dhcp_range":["10.0.0.5","10.0.0.9"],"router":"10.0.0.2","dns":["1.1.1.1"],"lease_minutes":5,"http_port":81,
            "ipxe":{"efi":{"name":"ipxe.efi","sha256":"0000000000000000000000000000000000000000000000000000000000000000"}},"dnsmasq":"/x/dnsmasq","work_dir":"/tmp/n","report_clients":true},
 "system":{"apply":"keep"},"ipc_name":"/tmp/x.sock","platform":"linux-riscv64"})"; // none that the tests run on

std::set<std::string> knownWords()
{
    // "app": in vms.github, which updraftd github-setup writes and nobody else.
    std::set<std::string> all{ "root", "kept", "app" };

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

}

class TstAgentSettings
{
public:
    // A key somebody adds to the parser alone would be one that nobody can set without an editor.
    void everyKeyOfTheParserIsSomewhere()
    {
        const auto known = knownWords();
        for (const char* file :
        {
            "libs/agent_config/src/AgentConfig.cpp", "libs/agent_config/src/NetbootConfig.cpp",
            "libs/agent_config/src/ConfigReader.cpp", "libs/agent_config/src/VmsReader.cpp",
            "libs/agent_config/src/NearbyConfig.cpp", "libs/boot_net/src/BootNetwork.cpp"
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
        const Json full = AgentSettingsRunning::json(kFull);
        const auto config = AgentConfig::fromJson(full.dump(), &why);
        const auto bare = AgentConfig::fromJson(
            AgentSettingsRunning::json(R"({"root_certificate":")" UPDRAFT_TEST_ROOT R"(","policy_repo":"x/y"})").dump(),
            &why);

        REQUIRE_MESSAGE((config && bare), why);

        int seen = 0;

        for (const auto* e : LocalSettings::all())
        {
            const Json said = SettingsSchema::at(full, e->path);
            const Json does = SettingValues::at(*config, e->path);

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
        const Json own = AgentSettingsRunning::json(R"({"scope":"user","root_certificate":")" UPDRAFT_TEST_ROOT
                                                    R"(","policy_repo":"x/y","products":[]})")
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
        REQUIRE(AgentSettingsRunning::json(read(file)) == own);
        REQUIRE(OwnFile::apply(
                    file, edit({ { Do::Set, "scripts.enabled", true }, { Do::Keep, "scripts.enabled", {} } })) == "");

        const Json now = AgentSettingsRunning::json(read(file));

        REQUIRE((now["scripts"]["enabled"] == Json(true) && now["locks"][0] == Json("scripts.enabled")));
        REQUIRE(
            base::Text::contains(OwnFile::apply(file, edit({ { Do::Clear, "scripts.enabled", {} } })), "meanwhile"));
    }

    void aRunningAgentTakesItOver()
    {
        AgentSettingsRunning running(R"(,"scripts":{"enabled":false})");
        const auto rows = running.rows();

        REQUIRE(rows.find("scripts.enabled")->source == SettingRow::Source::Here);
        REQUIRE(rows.find("terminal.enabled")->value == Json(false));

        const SettingsEdit edit
        {
            rows.version,
            {
                { Do::Set, "scripts.enabled", true },
                { Do::Set, "github_token", "very-secret" }
            }
        };

        REQUIRE(running.change(edit, std::string(64, '0')).exitCode == OwnFile::Refused);

        const auto done = running.change(edit);

        REQUIRE_MESSAGE(done.exitCode == 0, done.output);
        REQUIRE(running.change(edit).exitCode == OwnFile::Stale);

        const auto good = [](const Json& v)
        {
            const auto readRows = SettingRows::fromJson(v["settings"]);

            return !v["waiting"].asBool() && readRows->find("scripts.enabled")->value == Json(true) &&
                   readRows->find("github_token")->value == LocalSettings::kept();
        };

        REQUIRE(running.answers(good));

        const auto isInHistory = [](const Json& v)
        {
            return Text::contains(
                v.dump(), "settings changed on this computer: Scripts: Allowed, Where updates come from: GitHub token");
        };

        REQUIRE(running.answers(isInHistory, "history", ""));
        REQUIRE(!Text::contains(running.last.dump(), "very-secret"));
    }

    void whatTheAgentCannotStartWithIsTakenBack()
    {
        AgentSettingsRunning running;
        const std::string before = read(running.file);

        REQUIRE(Fs::writeFileAtomic(
            running.file, AgentSettingsRunning::json(before).set("install_mode", "never").dump(2))); // by hand
        REQUIRE(OwnFile::tell(running.file));

        const auto good = [](const Json& v)
        {
            return Text::contains(v["undone"].asString(), "install_mode");
        };

        REQUIRE(running.answers(good));
        REQUIRE(read(running.file) == before);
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
        const std::string file = dir.path() + "/request";
        const std::string text = R"({"server":"https://f.example.org","root":"pem","code":"A-B"})";

        REQUIRE(Fs::writeFileAtomic(file, text, Fs::Access::Private));

        std::string why;
        Enrollment::Request request;

        REQUIRE((!Enrollment::read(file, std::string(64, '0'), &request, &why) && request.server.empty()));
        REQUIRE((Enrollment::read(file, base::Crypto::sha256Hex(text), &request, &why) &&
                 request.server == "https://f.example.org" && request.root == "pem" && request.code == "A-B"));
        request.config = dir.path() + "/agent.json";
        REQUIRE((!Enrollment::prepare(request, &why) && Text::contains(why, "root certificate") &&
                 !Fs::existsAny(request.config)));
        REQUIRE(Fs::writeFileAtomic(file, "{}", Fs::Access::Private));
        REQUIRE(!Enrollment::read(file, base::Crypto::sha256Hex("{}"), &request, &why));
    }

    void localChangesDoNotCountAsStarts()
    {
        test::TempDir dir;
        const std::string file = dir.path() + "/agent.json";
        const std::string kept = dir.path() + CentralSettings::kFile;

        REQUIRE(
            Fs::writeFileAtomic(file,
                                AgentSettingsRunning::json(R"({"scope":"user","root_certificate":")" UPDRAFT_TEST_ROOT
                                                           R"(","policy_repo":"x/y","products":[]})")
                                    .set("state_dir", dir.path())
                                    .dump(),
                                Fs::Access::Private));

        SettingsKeeper keeper;

        keeper.offer(
            { SettingsSchema::Part::Everyday, 1, "m", {}, AgentSettingsRunning::json(R"({"keep_packages":9})") });
        REQUIRE(keeper.onTrial());
        REQUIRE(Fs::writeFileAtomic(kept, keeper.dump()));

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
