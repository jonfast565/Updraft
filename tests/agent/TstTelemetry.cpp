// Telemetry facts and fleet commands without Qt: the OS strings match what QSysInfo said (rules are written against
// them), and a verified command reaches only the agent's normal operations.
#include "support/TempDir.h"
#include "support/Test.h"
#include "TelemetryFakeTarget.h"
#include "updraft/agent/CommandDesk.h"
#include "updraft/agent/GeneralCommands.h"
#include "updraft/agent/InstallCommands.h"
#include "updraft/agent/ReportFacts.h"
#include "updraft/agent_config/AgentConfig.h"
#include "updraft/base/Arch.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Json.h"
#include "updraft/base/Os.h"
#include "updraft/base/OsVersion.h"
#include "updraft/base/Platform.h"
#include "updraft/base/SystemStats.h"
#include "updraft/base/Text.h"
#include "updraft/machine_facts/GuestProbe.h"
#include "updraft/machine_facts/TelemetryCollector.h"

#include <map>
#include <string>

using namespace updraft;
using namespace updraft::agent;
using namespace updraft::vm_hosts;
using base::OsVersion;
using base::Text;

class TstTelemetry
{
public:
    // The hypervisor from DMI, and its guest tools from the running processes, read from a fake root.
    void guestFactsFromAFakeRoot()
    {
        const auto tree = [](const std::map<std::string, std::string>& files)
        {
            auto dir = std::make_unique<::updraft::test::TempDir>();

            for (const auto& [path, text] : files)
            {
                ::updraft::base::Fs::makeDirs(dir->filePath(path.substr(0, path.find_last_of('/'))));
                ::updraft::base::Fs::writeFileAtomic(dir->filePath(path), text);
            }

            return dir;
        };

        const std::string flags = "processor : 0\nflags : fpu vme sse2\n";
        const auto fusion = tree(
        {
            { "sys/class/dmi/id/sys_vendor", "VMware, Inc.\n" },
            { "sys/class/dmi/id/product_name", "VMware20,1\n" },
            { "proc/1/comm", "systemd\n" },
            { "proc/412/comm", "vmtoolsd\n" },
            { "proc/cpuinfo", "processor : 0\n" }
        });
        auto root = GuestProbe::fromRoot(fusion->path());

        UPDRAFT_COMPARE(root.hypervisor, std::string("vmware"));
        UPDRAFT_COMPARE(root.guestTools, std::string("running"));

        const auto utm = tree(
        {
            { "sys/class/dmi/id/sys_vendor", "QEMU\n" },
            { "sys/class/dmi/id/product_name", "QEMU Virtual Machine\n" },
            { "proc/1/comm", "systemd\n" }
        });

        root = GuestProbe::fromRoot(utm->path());
        UPDRAFT_COMPARE(root.hypervisor, std::string("qemu"));
        UPDRAFT_COMPARE(root.guestTools, std::string("absent"));

        // a physical x86 machine: no hypervisor flag
        const auto metal = tree(
        {
            { "sys/class/dmi/id/sys_vendor", "Dell Inc.\n" },
            { "proc/cpuinfo", flags },
            { "proc/1/comm", "init\n" }
        });

        root = GuestProbe::fromRoot(metal->path());
        UPDRAFT_COMPARE(root.hypervisor, std::string("none"));
        UPDRAFT_COMPARE(root.guestTools, std::string("absent"));

        // a hypervisor it does not know, and an arm64 machine whose DMI says nothing: unknown, never none
        const auto other = tree(
            { { "sys/class/dmi/id/sys_vendor", "innotek GmbH\n" }, { "proc/cpuinfo", "flags : fpu hypervisor\n" } });

        UPDRAFT_COMPARE(GuestProbe::fromRoot(other->path()).hypervisor, std::string("unknown"));
        UPDRAFT_COMPARE(GuestProbe::fromRoot(other->path()).guestTools, std::string("unknown"));

        const auto arm = tree({ { "proc/cpuinfo", "processor : 0\nFeatures : fp asimd\n" } });

        UPDRAFT_COMPARE(GuestProbe::fromRoot(arm->path()).hypervisor, std::string("unknown"));

#ifndef _WIN32 // Linux names these folders with colons
        // VirtualBox on Arm: no DMI, but its own PCI device; an Intel one alone says nothing, and DMI comes first
        const std::string pci = "sys/bus/pci/devices/0000:00:0";
        const auto vbox = tree(
        {
            { pci + "1.0/vendor", "0x8086\n" },
            { pci + "4.0/vendor", "0x80ee\n" },
            { "proc/cpuinfo", "Features : fp\n" },
            { "proc/9/comm", "VBoxService\n" }
        });

        root = GuestProbe::fromRoot(vbox->path());
        UPDRAFT_COMPARE(root.hypervisor, std::string("virtualbox"));
        UPDRAFT_COMPARE(root.guestTools, std::string("running"));

        const auto intel = tree({ { pci + "1.0/vendor", "0x8086\n" }, { "proc/cpuinfo", "Features : fp\n" } });

        UPDRAFT_COMPARE(GuestProbe::fromRoot(intel->path()).hypervisor, std::string("unknown"));

        const auto both = tree({ { "sys/class/dmi/id/sys_vendor", "QEMU\n" }, { pci + "4.0/vendor", "0x80ee\n" } });

        UPDRAFT_COMPARE(GuestProbe::fromRoot(both->path()).hypervisor, std::string("qemu"));
        UPDRAFT_COMPARE(GuestProbe::fromDmi("Apple Inc.", "Apple Virtualization Generic Platform"),
                        std::string("apple"));
        UPDRAFT_COMPARE(GuestProbe::fromDmi("Apple Inc.", "Mac14,2"), std::string());
        UPDRAFT_COMPARE(GuestProbe::fromMacModel(false, "Mac14,2"), std::string("none"));
        UPDRAFT_COMPARE(GuestProbe::fromMacModel(true, "VMware20,1"), std::string("vmware"));
        UPDRAFT_COMPARE(GuestProbe::fromMacModel(true, "VirtualMac2,1"), std::string("apple"));
        UPDRAFT_COMPARE(GuestProbe::toolsFrom("qemu", { "qemu-ga" }, false),
                        std::string("unknown")); // /proc not readable
        UPDRAFT_COMPARE(GuestProbe::windowsService("vmware"), std::string("VMTools"));
        UPDRAFT_COMPARE(GuestProbe::windowsService("qemu"), std::string("QEMU-GA"));
        UPDRAFT_COMPARE(GuestProbe::windowsService("apple"), std::string()); // no service known: the fact stays unknown

        // this machine reports both facts, whatever they are
        const auto here = GuestProbe::probe();

        REQUIRE(!here.hypervisor.empty());
        REQUIRE(!here.guestTools.empty());
#endif
    }

    // Qt's /etc readers, quirks included: only double quotes are taken off, and a last line with no newline loses
    // its final character.
    void linuxReleaseFiles()
    {
        const auto with = [](std::map<std::string, std::string> files)
        {
            return [files](const std::string& p)
            {
                const auto it = files.find(p);

                return it == files.end() ? std::string() : it->second;
            };
        };

        UPDRAFT_COMPARE(OsVersion::linuxPrettyName(
                            with(
                            {
                                {
                                    "/etc/os-release",
                                    "ID=ubuntu\nPRETTY_NAME=\"Ubuntu 24.04.1 LTS\"\nVERSION_ID=\"24.04\"\n"
                                }
                            }),
                            "Linux 6.8"),
                        std::string("Ubuntu 24.04.1 LTS"));
        UPDRAFT_COMPARE(
            OsVersion::linuxPrettyName(with({ { "/usr/lib/os-release", "PRETTY_NAME='Arch Linux'\n" } }), "Linux 6.8"),
            std::string("'Arch Linux'"));
        UPDRAFT_COMPARE(
            OsVersion::linuxPrettyName(with({ { "/etc/os-release", "PRETTY_NAME=\"Fedora 41\"" } }), "Linux 6.8"),
            std::string("\"Fedora 41"));
        UPDRAFT_COMPARE(OsVersion::linuxPrettyName(with({ { "/etc/os-release", "ID=x\n" } }), "Linux 6.8"),
                        std::string("Linux 6.8"));
        UPDRAFT_COMPARE(
            OsVersion::linuxPrettyName(
                with(
                {
                    { "/etc/lsb-release", "DISTRIB_ID=Foo\nDISTRIB_RELEASE=2\nDISTRIB_DESCRIPTION=Foo\n" },
                    { "/etc/foo-release", "  Foo Linux 2 (Bar)\n" }
                }),
                "Linux 6.8"),
            std::string("Foo Linux 2 (Bar)"));
        UPDRAFT_COMPARE(OsVersion::linuxPrettyName(
                            with({ { "/etc/redhat-release", "Red Hat Enterprise Linux release 9.4 (Plow)\nmore\n" } }),
                            "Linux 6.8"),
                        std::string("Red Hat Enterprise Linux release 9.4 (Plow)"));
        UPDRAFT_COMPARE(OsVersion::linuxPrettyName(with({ { "/etc/debian_version", "12.5\n" } }), "Linux 6.8"),
                        std::string("Linux 6.8"));
    }

    void utf16Slices()
    {
        UPDRAFT_COMPARE(Text::leftUtf16("ab😀cd", 3), std::string("ab"));
        UPDRAFT_COMPARE(Text::leftUtf16("ab😀cd", 4), std::string("ab😀"));
        UPDRAFT_COMPARE(Text::rightUtf16("ab😀cd", 3), std::string("cd"));
        UPDRAFT_COMPARE(Text::rightUtf16("ab😀cd", 4), std::string("😀cd"));
        UPDRAFT_COMPARE(Text::leftUtf16("é", 10), std::string("é"));
    }

    // Processor load, memory and disk space: the Linux text formats, the percentage, and the live readings' sanity.
    void loadFactsFromProcText()
    {
        using base::SystemStats;
        const auto procStat = SystemStats::parseProcStat("cpu  100 0 50 800 50 0 0 0 0 0\ncpu0 1 2 3 4\n");

        REQUIRE(procStat.valid);
        UPDRAFT_COMPARE(procStat.total, std::uint64_t(1000));
        UPDRAFT_COMPARE(procStat.busy, std::uint64_t(150)); // idle and iowait are not busy

        const auto otherProcStat = SystemStats::parseProcStat("cpu  200 0 100 900 50 0 0 0\n");

        UPDRAFT_COMPARE(SystemStats::cpuPercent(procStat, otherProcStat), 60.0); // 150 busy of 250 more ticks
        UPDRAFT_COMPARE(SystemStats::cpuPercent(otherProcStat, procStat), -1.0); // time does not run backwards
        UPDRAFT_COMPARE(SystemStats::cpuPercent(procStat, procStat), -1.0);
        UPDRAFT_COMPARE(SystemStats::cpuPercent({}, otherProcStat), -1.0);
        REQUIRE(!SystemStats::parseProcStat("intr 1 2 3").valid);
        REQUIRE(!SystemStats::parseProcStat("cpu 1 2 x 4").valid);
        REQUIRE(!SystemStats::parseProcStat("").valid);

        const auto mem =
            SystemStats::parseMeminfo("MemTotal:       16384000 kB\nMemFree: 100 kB\nMemAvailable:    4096000 kB\n");

        REQUIRE(mem.valid());
        UPDRAFT_COMPARE(mem.totalBytes, std::int64_t(16384000) * 1024);
        UPDRAFT_COMPARE(mem.usedBytes, std::int64_t(12288000) * 1024);
        REQUIRE(!SystemStats::parseMeminfo("MemTotal: 10 kB\n").valid()); // no MemAvailable
        REQUIRE(!SystemStats::parseMeminfo("MemTotal: 10 kB\nMemAvailable: 99 kB\n")
                     .valid()); // more available than there is
        REQUIRE(!SystemStats::parseProcStat("cpu 99999999999999999 1 1 1")
                     .valid); // absurd counters are refused, never summed
        REQUIRE(!SystemStats::parseMeminfo("MemTotal: 9000000000000000 kB\nMemAvailable: 1 kB\n").valid());
        UPDRAFT_COMPARE(SystemStats::gigabytes(std::int64_t(1) << 30), 1.0);
        UPDRAFT_COMPARE(SystemStats::gigabytes(-1), -1.0);
    }

    void liveReadingsAreSane()
    {
        using base::SystemStats;
        const auto mem = SystemStats::memory();

        REQUIRE(mem.valid());

        const ::updraft::test::TempDir dir;
        const auto disk =
            SystemStats::disk(dir.filePath("not/made/yet")); // the volume of the nearest folder that exists

        REQUIRE(disk.valid());
        REQUIRE(disk.totalBytes >= base::Fs::freeBytes(dir.path()));

        const auto cpu = SystemStats::cpuTimes();

        REQUIRE(cpu.valid);
        REQUIRE(cpu.busy <= cpu.total);
    }

    // The new facts sit under the telemetry opt-in with the others; a load figure the OS would not give is left out.
    void telemetryCarriesLoadFacts()
    {
        const ::updraft::test::TempDir dir;
        AgentConfig cfg;
        cfg.stateDir = dir.path();
        cfg.platform = "macos-arm64";
        TelemetryCollector::Inputs in;
        in.cpuPercent = 37.5;
        const base::Json facts = TelemetryCollector::collect(cfg, in)["facts"];

        UPDRAFT_COMPARE(facts["cpu.percent"].asNumber(), 37.5);
        REQUIRE(facts["memory.total_gb"].asNumber() > 0);
        REQUIRE(facts["memory.used_gb"].asNumber() <= facts["memory.total_gb"].asNumber());
        REQUIRE(facts["disk.total_gb"].asNumber() > 0);
        REQUIRE(facts["disk.used_gb"].asNumber() <= facts["disk.total_gb"].asNumber());
        REQUIRE(facts["disk.free_gb"].asNumber() >= 0);
        in.cpuPercent = -1; // not measured yet (the first report after start)
        REQUIRE(TelemetryCollector::collect(cfg, in)["facts"]["cpu.percent"].isNull());
    }

    // Counts and one word for each pool, and the two numbers alerts go by.
    void buildPools()
    {
        const ::updraft::test::TempDir dir;
        AgentConfig cfg;
        cfg.vms.enabled = true;
        cfg.stateDir = dir.path();
        TelemetryCollector::Inputs in;

        REQUIRE(!TelemetryCollector::collect(cfg, in)["facts"].contains("vms.pools_stopped"));
        in.pools["linux"].waiting = 1;
        in.pools["windows"].state = "stopped";
        in.runnerDays = -2;

        const base::Json facts = TelemetryCollector::collect(cfg, in)["facts"];

        UPDRAFT_COMPARE(facts["vmpool.linux"].asString(), std::string("state=on vms=0/1/0/0/0 done=0 failed=0"));
        UPDRAFT_COMPARE(facts["vms.pools_stopped"].asNumber(), 1.0);
        UPDRAFT_COMPARE(facts["vms.pool_runner_days"].asNumber(), -2.0);
    }

    // No version is not the end of it: the agent says whether the package is absent or whether it cannot tell.
    void packagesWithoutAVersionSayWhy()
    {
        const ::updraft::test::TempDir dir;
        AgentConfig cfg;
        cfg.stateDir = dir.path();
        cfg.osPackages.enabled = true;
        TelemetryCollector::Inputs in;
        in.packages = { "updraft-no-such-package", std::string(90, 'x') };
        const base::Json facts = TelemetryCollector::collect(cfg, in)["facts"];

        REQUIRE(!facts.contains("package.updraft-no-such-package.version"));

        for (const auto& [key, v] : facts.object())
        {
            REQUIRE_MESSAGE(key.size() <= TelemetryCollector::kMaxKey, key);
        }

        const std::string manager = facts["os.package_manager"].asString();
        const std::string state = facts["package.updraft-no-such-package.state"].asString();
        if (manager == "none")
        {
            REQUIRE(state.empty());
        }
        else
        {
            REQUIRE_MESSAGE((state == "absent" || (state == "unknown" && manager == "winget")),
                            (manager + ": " + state));
        }
    }

    // The VMs signed commands made here, with what was last done to each, only while the owner's vms is on; at most
    // kMaxVmFacts of them, so the report stays within the server's limit on facts.
    void vmFactsNameWhatWasLastDone()
    {
        const ::updraft::test::TempDir dir;
        AgentConfig cfg;
        cfg.stateDir = dir.path();
        cfg.platform = "macos-arm64";
        TelemetryCollector::Inputs in;

        in.vms =
        {
            {
                "lab01",
                "fusion",
                "/v/lab01.vmx",
                "suspended"
            },
            {
                "lab02",
                "utm",
                "A1",
                ""
            }
        };

        REQUIRE(!TelemetryCollector::collect(cfg, in)["facts"].contains("vms.count"));
        cfg.vms.enabled = true;

        base::Json facts = TelemetryCollector::collect(cfg, in)["facts"];

        UPDRAFT_COMPARE(facts["vms.count"].asNumber(), 2.0);
        UPDRAFT_COMPARE(facts["vm.lab01"].asString(), std::string("suspended"));
        UPDRAFT_COMPARE(facts["vm.lab02"].asString(), std::string("unknown"));
        UPDRAFT_COMPARE(facts["vms.on.fusion"].asString(), std::string("lab01"));
        UPDRAFT_COMPARE(facts["vms.on.utm"].asString(), std::string("lab02"));
        REQUIRE((!facts.contains("vms.networks") && !facts.contains("vms.templates")));

        cfg.vms.networks =
        {
            {
                "lab",
                {}
            },
            {
                "office",
                {}
            }
        };

        cfg.vms.templates =
        {
            {
                "base",
                "/v/base.vmx"
            }
        };

        cfg.vms.images =
        {
            {
                "debian-13",
                { "/v/d.qcow2", "qcow2", "/v/seed", "" }
            }
        };

        facts = TelemetryCollector::collect(cfg, in)["facts"];
        UPDRAFT_COMPARE(facts["vms.networks"].asString(), std::string("lab office"));
        UPDRAFT_COMPARE(facts["vms.templates"].asString(), std::string("base"));
        UPDRAFT_COMPARE(facts["vms.images"].asString(), std::string("debian-13"));

        in.vms.push_back({ "xp", "proxmox", "105/0f0f", "started" });
        in.vms.back().permanent = true;
        facts = TelemetryCollector::collect(cfg, in)["facts"];
        UPDRAFT_COMPARE(facts["vms.permanent"].asString(), std::string("xp"));
        REQUIRE((!facts.contains("vms.page.proxmox") && !facts.contains("vmpage.xp"))); // the owner named no page
        cfg.vms.proxmox.page = "https://10.0.0.2:8006";
        facts = TelemetryCollector::collect(cfg, in)["facts"];
        UPDRAFT_COMPARE(facts["vms.page.proxmox"].asString(), std::string("https://10.0.0.2:8006"));
        UPDRAFT_COMPARE(facts["vmpage.xp"].asString(), std::string("105")); // not its UUID
        REQUIRE(!facts.contains("vmpage.lab01"));

        in.otherVms =
        {
            {
                "fusion",
                { "Windows 11", "a/b", std::string(106, 'x'), std::string(130, 'y'), "last" }
            },
            {
                "utm",
                {}
            }
        };

        REQUIRE(!TelemetryCollector::collect(cfg, in)["facts"].contains(
            "vms.others.fusion")); // only with the owner's switch
        cfg.vms.copyAny = true;

        const base::Json others = TelemetryCollector::collect(cfg, in)["facts"];

        UPDRAFT_COMPARE(others["vms.others.fusion"].asString(), "Windows 11/" + std::string(106, 'x'));
        UPDRAFT_COMPARE(others["vms.others.fusion.2"].asString(), std::string("last"));
        REQUIRE((!others.contains("vms.others.utm") && !others.contains("vms.others.fusion.3")));

        // a first name as long as a fact may be starts at the first part
        in.otherVms =
        {
            {
                "fusion",
                { std::string(120, 'z'), "last" }
            }
        };

        const base::Json longFirst = TelemetryCollector::collect(cfg, in)["facts"];

        UPDRAFT_COMPARE(longFirst["vms.others.fusion"].asString(), std::string(120, 'z'));
        UPDRAFT_COMPARE(longFirst["vms.others.fusion.2"].asString(), std::string("last"));
        cfg.vms.copyAny = false;
        REQUIRE(!base::Text::contains(facts.dump(), "/v/base"));
        REQUIRE(!base::Text::contains(facts.dump(), "/v/lab01")); // never the path or the hypervisor's id

        // snapshots: how many, and the ones this agent took; not known, unsupported and off are said, not guessed
        UPDRAFT_COMPARE(facts["vmsnaps.lab01"].asString(), std::string("unknown"));
        UPDRAFT_COMPARE(facts["vmsnaps.lab02"].asString(), std::string("unsupported"));

        const std::string longest(32, 's');

        in.vms[0].snapshots =
            VmSnapshotList
        {
            3,
            {
                { "before-2-1-0", "2026-12-21T10:00:00Z", 1234, VmSnapshot::Memory::With },
                { longest, "", -1, VmSnapshot::Memory::Unknown }
            }
        };

        facts = TelemetryCollector::collect(cfg, in)["facts"];
        UPDRAFT_COMPARE(facts["vmsnaps.lab01"].asString(), std::string("3"));
        UPDRAFT_COMPARE(facts["vmsnap.lab01.before-2-1-0"].asString(), std::string("2026-12-21T10:00:00Z 1234 with"));
        UPDRAFT_COMPARE(facts["vmsnap.lab01." + longest].asString(), std::string("? ? ?"));
        cfg.vms.maxSnapshots = 0;
        UPDRAFT_COMPARE(TelemetryCollector::collect(cfg, in)["facts"]["vmsnaps.lab01"].asString(), std::string("off"));
        cfg.vms.maxSnapshots = 3;

        // many long names stay within the server's limits (60 facts, 80 characters a name, 120 a value)
        in.vms.clear();

        for (int i = 0; i < 20; ++i)
        {
            OwnedVm v{ std::string(37, 'v') + std::to_string(100 + i), "fusion", "/v/x.vmx", "started" };

            v.snapshots = VmSnapshotList
            {
                16,
                {}
            };

            for (int s = 0; s < 16; ++s)
            {
                v.snapshots->taken.push_back(
                {
                    std::string(30, 's') + std::to_string(10 + s), "2026-12-21T10:00:00Z", 1LL << 62,
                    VmSnapshot::Memory::Without
                });
            }

            in.vms.push_back(v);
        }

        facts = TelemetryCollector::collect(cfg, in)["facts"];
        REQUIRE(facts.size() <= 60);

        std::size_t listed = 0;

        for (const auto& [key, value] : facts.object())
        {
            REQUIRE(key.size() <= 80);
            REQUIRE(value.asString().size() <= 120);
            listed += key.starts_with("vmsnap.");
        }

        REQUIRE((listed == TelemetryCollector::kMaxSnapshotFacts ||
                 (listed > 0 && facts.size() == TelemetryCollector::kServerMaxFacts)));
        in.vms.clear();

        for (int i = 0; i < 40; ++i)
        {
            in.vms.push_back({ "vm" + std::to_string(i), "utm", "X", "started" });
        }

        facts = TelemetryCollector::collect(cfg, in)["facts"];
        UPDRAFT_COMPARE(facts["vms.count"].asNumber(), 40.0);
        REQUIRE(!facts.contains("vm.vm16"));
        REQUIRE(facts.size() <= 60);
    }

    void commandsUseTheTargetsOperations()
    {
        TelemetryFakeTarget target;
        CommandDesk desk;

        desk.add(std::make_shared<GeneralCommands>(target));
        desk.add(std::make_shared<InstallCommands>(target));

        fleet::Command command;
        command.action = fleet::CommandAction::Install;
        command.product = "other";
        command.version = "2.0.0";

        UPDRAFT_COMPARE(desk.run({ command }).code, std::string("no-product"));
        command.product = "app";
        target.deferral = "outside the maintenance window";
        UPDRAFT_COMPARE(desk.run({ command }).code, std::string("held"));
        command.overrideWindow = true;
        command.acceptLicense = "EULA";
        UPDRAFT_COMPARE(desk.run({ command }).outcome, std::string("applied"));
        target.ok = false;
        command.action = fleet::CommandAction::Rollback;

        const auto result = desk.run({ command });

        UPDRAFT_COMPARE(result.outcome + " " + result.code, std::string("failed rollback"));
        command.action = fleet::CommandAction::Pause;
        desk.run({ command });
        UPDRAFT_COMPARE(target.calls, (std::vector<std::string>
        {
            "licence app EULA", "install app 2.0.0", "rollback app 2.0.0", "pause"
        }));
    }

    void namesOfMacVersions()
    {
        using base::OsVersion;

        UPDRAFT_COMPARE(OsVersion::macPrettyName(15, 2, 0), std::string("macOS Sequoia (15.2)"));
        UPDRAFT_COMPARE(OsVersion::macPrettyName(26, 1, 3), std::string("macOS Tahoe (26.1.3)"));
        UPDRAFT_COMPARE(OsVersion::macPrettyName(10, 15, 7), std::string("macOS Catalina (10.15.7)"));
        UPDRAFT_COMPARE(OsVersion::macPrettyName(27, 2, 1), std::string("macOS 27.2.1"));
        UPDRAFT_COMPARE(OsVersion::macPrettyName(28, 0, 0), std::string("macOS 28.0"));
    }

    void aReportHasNoNamesUnlessTheOwnerSaysSo()
    {
        AgentConfig config;

        config.platform = "macos-arm64";
        config.checkIntervalMinutes = 60;
        config.hostGroups = { "lab" };
        config.stateDir = base::Platform::tempDir();

        const TelemetryCollector::Inputs in
        {
            120,
            3,
            "00ff",
            "1.2.0",
            -1,
            {},
            {}
        };

        const base::Json collected = TelemetryCollector::collect(config, in);

        UPDRAFT_COMPARE(collected["type"].asString(), std::string("telemetry"));
        UPDRAFT_COMPARE(collected["machine"].asString(), std::string("00ff"));
        UPDRAFT_COMPARE(collected["host_groups"][std::size_t(0)].asString(), std::string("lab"));
        UPDRAFT_COMPARE(collected["facts"]["agent.uptime_s"].asNumber(), 120.0);
        UPDRAFT_COMPARE(collected["facts"]["os.version"].asString(), base::OsVersion::prettyName().substr(0, 100));
        REQUIRE((!collected.contains("hostname") && !collected.contains("label")));
        config.report.identify = true;
        config.report.label = "Desk";

        const base::Json named = TelemetryCollector::collect(config, in);

        UPDRAFT_COMPARE(named["label"].asString(), std::string("Desk"));
        UPDRAFT_COMPARE(named["hostname"].asString(), base::Platform::hostName().substr(0, 100));
    }

    // Only the phase goes to the fleet: the text can have paths and names in it.
    void anErrorIsReportedByItsPhase()
    {
        for (const auto& [error, code] : std::map<std::string, std::string>
        {
            { "", "" },
            { "resolve: no release", "resolve" },
            { "verify: bad signature", "verify" },
            { "download: HTTP 404", "download" },
            { "preflight: disk", "preflight" },
            { "health check failed", "health" },
            { "cancelled", "cancelled" },
            { "download: cancelled", "cancelled" },
            { "resolve: cancelled", "cancelled" },
            { "cancelled by user", "install" },
            { "/Users/x/app: denied", "install" },
            { "verifying", "install" }
        })
        {
            UPDRAFT_COMPARE(ReportFacts::errorCode(error), code);
        }
    }
};

UPDRAFT_CASE(TstTelemetry, linuxReleaseFiles)
UPDRAFT_CASE(TstTelemetry, guestFactsFromAFakeRoot)
UPDRAFT_CASE(TstTelemetry, utf16Slices)
UPDRAFT_CASE(TstTelemetry, commandsUseTheTargetsOperations)
UPDRAFT_CASE(TstTelemetry, loadFactsFromProcText)
UPDRAFT_CASE(TstTelemetry, liveReadingsAreSane)
UPDRAFT_CASE(TstTelemetry, telemetryCarriesLoadFacts)
UPDRAFT_CASE(TstTelemetry, buildPools)
UPDRAFT_CASE(TstTelemetry, packagesWithoutAVersionSayWhy)
UPDRAFT_CASE(TstTelemetry, vmFactsNameWhatWasLastDone)
UPDRAFT_CASE(TstTelemetry, namesOfMacVersions)
UPDRAFT_CASE(TstTelemetry, aReportHasNoNamesUnlessTheOwnerSaysSo)
UPDRAFT_CASE(TstTelemetry, anErrorIsReportedByItsPhase)
