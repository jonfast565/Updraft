// Volumes and the health of disks: the report as it is written, read and asked by rules, and the collector on recorded
// tool output and a fake Linux. A disk nobody can judge is unknown, never healthy.
#include "support/TempDir.h"
#include "support/Test.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Text.h"
#include "updraft/machine_facts/DiskCollector.h"

using namespace updraft;
using namespace updraft::agent;
using base::Json;
using Health = DiskReport::Health;
using Outcome = base::Process::Outcome;

namespace
{

Outcome printed(std::string text, int exitCode = 0)
{
    Outcome outcome;
    outcome.started = true;
    outcome.exitCode = exitCode;
    outcome.output = std::move(text);

    return outcome;
}

std::string said(const DiskReport::Disk& d)
{
    return DiskReport::healthName(d.health) + (d.reason.empty() ? "" : " " + d.reason);
}

std::string judged(int exitCode, const std::string& json)
{
    DiskReport::Disk disk
    {
        "sda",
        "Disk",
        100,
        Health::Unknown,
        {}
    };

    DiskCollector::smart(exitCode, json, &disk);
    return said(disk);
}

std::string info(const std::string& model, const std::string& smart, const std::string& kind = "Unknown")
{
    return "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<!DOCTYPE plist PUBLIC \"-//Apple//DTD PLIST 1.0//EN\" \"http://www.apple.com/DTDs/PropertyList-1.0.dtd\">\n<plist version=\"1.0\"><dict>"
           "<key>MediaName</key><string>" +
           model + "</string><key>SMARTStatus</key><string>" + smart +
           "</string><key>TotalSize</key><integer>1099511627776</integer>"
           "<key>VirtualOrPhysical</key><string>" +
           kind + "</string></dict></plist>";
}

const std::string kMounts = "22 1 254:1 / / rw,relatime shared:1 - ext4 /dev/vda1 rw\n"
                            "23 22 0:21 / /proc rw - proc proc rw\n"
                            "24 22 0:22 / /run rw - tmpfs tmpfs rw\n"
                            "25 22 8:17 / /srv/big\\040data rw - xfs /dev/sdb1 rw\n"
                            "26 22 8:17 / /srv/big\\040data/again/deeper rw - xfs /dev/sdb1 rw\n"
                            "27 22 0:40 / /mnt/nas rw - nfs4 nas:/export rw\n"
                            "28 22 0:41 / /mnt/share rw - cifs //nas/share rw\n"
                            "29 22 8:17 /etc/hosts /etc/hosts rw - ext4 /dev/sdc1 rw\n"
                            "30 22 0:50 /@home /home rw - btrfs /dev/sdd1 rw\n"
                            "31 22 0:50 /@log /var/log rw - btrfs /dev/sdd1 rw\n"
                            "broken line\n";

}

class TstDisks
{
public:
    void volumesGetNamesOfTheirOwn()
    {
        UPDRAFT_COMPARE(DiskReport::nameFor("/var/log"), std::string("var-log"));
        UPDRAFT_COMPARE(DiskReport::nameFor("D:\\"), std::string("d"));
        UPDRAFT_COMPARE(DiskReport::nameFor("/Volumes/Time Machine"), std::string("time-machine"));
        UPDRAFT_COMPARE(DiskReport::nameFor("///"), std::string("volume"));

        DiskReport report;

        report.add("/Volumes/System", false, 10, 1); // only the system's own volume is called that
        report.add("/", true, 100, 91.26);
        report.add("/a b", false, 10, 1);
        report.add("/a-b", false, 10, 12); // more used than there is: full
        report.add("/none", false, 0, 0);  // no size

        std::string names;

        for (const auto& v : report.volumes)
        {
            names += v.name + " ";
        }

        UPDRAFT_COMPARE(names, std::string("system-2 system a-b a-b-2 "));
        UPDRAFT_COMPARE(report.volumes[1].usedPercent(), 91);
        UPDRAFT_COMPARE(report.volumes[3].usedPercent(), 100);

        for (int i = 0; i < 100; ++i)
        {
            report.add("/x" + std::to_string(i), false, 1, 0);
        }

        UPDRAFT_COMPARE(report.volumes.size(), DiskReport::kMost);
    }

    void whatIsSentIsReadBack()
    {
        DiskReport report;

        report.add("/", true, 100, 40);

        report.disks =
        {
            {
                "sda",
                "Fast disk",
                931.5,
                Health::Good,
                {}
            },
            {
                "sdb",
                {},
                10,
                Health::Unknown,
                "no-tool"
            }
        };

        const auto back = DiskReport::read(report.toJson());

        REQUIRE(back);
        REQUIRE(*back == report);

        const Json volume = Json().set("name", "system").set("shown", "/").set("total_gb", 10).set("used_gb", 1);
        const Json disk = Json().set("name", "sda").set("size_gb", 10).set("health", "good");

        const auto read = [](Json v, Json d)
        {
            return DiskReport::read(Json().set("volumes", std::move(v)).set("disks", std::move(d))).has_value();
        };

        const auto one = [](const Json& j)
        {
            return Json(Json::Array{ j });
        };

        REQUIRE(read(one(volume), one(disk)));
        REQUIRE(!read(Json(Json::Array{ volume, volume }), one(disk))); // a name twice

        for (const Json& bad :
             {
                 Json(volume).set("used_gb", 11), Json(volume).set("total_gb", 0), Json(volume).set("name", "A b"),
                 Json(volume).set("shown", "a\nb"), Json(volume).set("total_gb", "10"), Json("x")
             })
        {
            REQUIRE_MESSAGE(!read(one(bad), one(disk)), bad.dump().c_str());
        }

        for (const Json& bad :
             {
                 Json(disk).set("health", "fine"), Json(disk).set("name", ""), Json(disk).set("size_gb", -1),
                 Json(disk).set("model", 5), Json(disk).set("reason", "Two words")
             })
        {
            REQUIRE_MESSAGE(!read(one(volume), one(bad)), bad.dump().c_str());
        }

        REQUIRE(!DiskReport::read(Json::Array{}));
    }

    void rulesAskWhatIsKnown()
    {
        DiskReport report;

        UPDRAFT_COMPARE(report.facts()["disks.failing"].asString(),
                        std::string("unknown")); // no disk was seen: not "no"
        REQUIRE(!report.facts().contains("disks.fullest_percent"));
        report.add("/", true, 100, 40);
        report.add("/home", false, 100, 95);

        report.disks =
        {
            {
                "sda",
                {},
                10,
                Health::Good,
                {}
            }
        };

        UPDRAFT_COMPARE(report.facts()["disks.failing"].asString(), std::string("no"));
        UPDRAFT_COMPARE(report.facts()["disks.fullest_percent"].asInt(), std::int64_t(95));
        UPDRAFT_COMPARE(report.facts()["volume.home.free_gb"].asNumber(), 5.0);
        report.disks.push_back({ "sdb", {}, 10, Health::Unknown, "no-tool" });
        UPDRAFT_COMPARE(report.facts()["disks.failing"].asString(), std::string("unknown"));
        report.disks.push_back({ "sdc", {}, 10, Health::Failing, {} });
        UPDRAFT_COMPARE(report.facts()["disks.failing"].asString(), std::string("yes"));
    }

    void smartctlsAnswers()
    {
        UPDRAFT_COMPARE(judged(0, R"({"smart_status":{"passed":true}})"), std::string("good"));
        UPDRAFT_COMPARE(judged(64, R"({"smart_status":{"passed":true}})"),
                        std::string("good")); // errors in its log, long ago
        UPDRAFT_COMPARE(judged(8, R"({"smart_status":{"passed":false}})"), std::string("failing"));
        UPDRAFT_COMPARE(
            judged(
                2,
                R"({"smartctl":{"messages":[{"string":"Smartctl open device: /dev/sda failed: Permission denied"}]}})"),
            std::string("unknown permission"));
        UPDRAFT_COMPARE(judged(2, R"-({"smartctl":{"messages":[{"string":"Device is in STANDBY mode, exit(2)"}]}})-"),
                        std::string("unknown asleep"));
        UPDRAFT_COMPARE(judged(2, R"({"smartctl":{"messages":[{"string":"No such device"}]}})"),
                        std::string("unknown failed"));
        UPDRAFT_COMPARE(judged(0, "{}"), std::string("unknown unsupported"));
        UPDRAFT_COMPARE(judged(0, "smartctl 7.4"), std::string("unknown output"));
        UPDRAFT_COMPARE(judged(0, R"({"smart_status":{"passed":"yes"}})"), std::string("unknown unsupported"));
    }

    void aSleepingDiskIsWhatItWas()
    {
        DiskReport before;
        DiskReport now;

        before.disks =
        {
            {
                "sda",
                "One",
                10,
                Health::Good,
                {}
            },
            {
                "sdb",
                "Two",
                10,
                Health::Good,
                {}
            }
        };

        now.disks =
        {
            {
                "sda",
                "One",
                10,
                Health::Unknown,
                "asleep"
            },
            {
                "sdb",
                "Another",
                10,
                Health::Unknown,
                "asleep"
            }
        };

        now = DiskCollector::keepAsleep(now, before);
        UPDRAFT_COMPARE(said(now.disks[0]), std::string("good"));
        UPDRAFT_COMPARE(said(now.disks[1]), std::string("unknown asleep")); // another disk in its place
    }

    void diskutilsAnswers()
    {
        const auto disk = [](const std::string& plist)
        {
            return said(DiskCollector::macDisk("disk0", plist));
        };

        UPDRAFT_COMPARE(disk(info("APPLE SSD AP1024Z", "Verified")), std::string("good"));
        UPDRAFT_COMPARE(disk(info("Old disk", "Failing")), std::string("failing"));
        UPDRAFT_COMPARE(disk(info("USB disk", "Not Supported")), std::string("unknown unsupported"));
        UPDRAFT_COMPARE(disk(info("Disk Image", "Verified", "Virtual")), std::string("unknown virtual"));
        UPDRAFT_COMPARE(disk(info("VMware Virtual S", "Verified")), std::string("unknown virtual"));
        UPDRAFT_COMPARE(disk("Could not find disk"), std::string("unknown output"));
        UPDRAFT_COMPARE(DiskCollector::macDisk("disk0", info("A", "Verified")).sizeGb, 1024.0);

        const auto found = DiskCollector::macDisks(
            "<plist version=\"1.0\"><dict><key>WholeDisks</key><array><string>disk0</string><string>disk4s1</string><string>-x</string><string>disk12</string></array></dict></plist>");

        UPDRAFT_COMPARE(found, (std::vector<std::string>{ "disk0", "disk12" }));
    }

    void onlyLocalVolumesCount()
    {
        std::string at;

        for (const auto& m : DiskCollector::localMounts(kMounts))
        {
            at += m.at + "|";
        }

        UPDRAFT_COMPARE(at, std::string("/|/home|/srv/big data|")); // no network, nothing made up, each once
    }

    void aLinuxMachine()
    {
        test::TempDir root;

        const auto file = [&root](const std::string& path, const std::string& text)
        {
            const std::string full = root.filePath(path);

            base::Fs::makeDirs(full.substr(0, full.find_last_of('/')));
            REQUIRE(base::Fs::writeFileAtomic(full, text));
        };

        file("proc/self/mountinfo", kMounts);

        for (const char* d : { "vda", "sda", "loop0", "dm-0", "sr0", "nvme0n1" })
        {
            file(std::string("sys/block/") + d + "/size", "2097152\n");
        }

        file("sys/block/sde/size", "0\n"); // a card reader without a card
        file("sys/block/sda/device/vendor", "ATA     \n");
        file("sys/block/sda/device/model", "Samsung SSD\n");
        file("sys/block/nvme0n1/device/model", "WD Black\n");

        std::vector<std::string> asked;
        std::vector<std::string> ran;

        const auto space = [&asked](const std::string& at, double* total, double* used)
        {
            asked.push_back(at);

            *total = 100;
            *used = 50;

            return at != "/home";
        };

        const auto exec = [&ran](const std::string& program, const std::vector<std::string>& args)
        {
            ran.push_back(program + " " + base::Text::join(args, " "));
            return args.back() == "/dev/sda" ? printed(R"({"smart_status":{"passed":false}})", 8)
                                             : printed(R"({"smart_status":{"passed":true}})");
        };

        const auto all = [&]
        {
            std::string out;

            for (const auto& d : DiskCollector::fromRoot(root.path(), exec, space).disks)
            {
                out += d.name + ": " + d.model + ", " + said(d) + "; ";
            }

            return out;
        };

        UPDRAFT_COMPARE(
            all(),
            std::string(
                "nvme0n1: WD Black, unknown no-tool; sda: ATA Samsung SSD, unknown no-tool; vda: , unknown virtual; "));
        file("usr/sbin/smartctl", "");
        UPDRAFT_COMPARE(
            all(), std::string("nvme0n1: WD Black, good; sda: ATA Samsung SSD, failing; vda: , unknown virtual; "));
        UPDRAFT_COMPARE(ran[0], std::string("/usr/sbin/smartctl -j -i -H -n standby /dev/nvme0n1")); // wakes no disk

        for (const std::string& at : asked)
        {
            REQUIRE(!base::Text::contains(at, "/mnt/")); // a server that is gone would hold it up
        }

        const DiskReport report = DiskCollector::fromRoot(root.path(), exec, space);

        UPDRAFT_COMPARE(report.volumes.size(), std::size_t(2));
        UPDRAFT_COMPARE(report.volumes[0].name, std::string("system"));
        REQUIRE(DiskReport::read(report.toJson()));
    }

    void thisMachine()
    {
        const DiskReport report = DiskCollector::collect({});

        REQUIRE(DiskReport::read(report.toJson()));
#ifdef __APPLE__
        REQUIRE(!report.volumes.empty());
        UPDRAFT_COMPARE(report.volumes[0].name, std::string("system"));

        for (const auto& v : report.volumes)
        {
            REQUIRE(v.shown.find("/System/Volumes") == std::string::npos);
        }
#endif
    }
};

UPDRAFT_CASE(TstDisks, volumesGetNamesOfTheirOwn)
UPDRAFT_CASE(TstDisks, whatIsSentIsReadBack)
UPDRAFT_CASE(TstDisks, rulesAskWhatIsKnown)
UPDRAFT_CASE(TstDisks, smartctlsAnswers)
UPDRAFT_CASE(TstDisks, aSleepingDiskIsWhatItWas)
UPDRAFT_CASE(TstDisks, diskutilsAnswers)
UPDRAFT_CASE(TstDisks, onlyLocalVolumesCount)
UPDRAFT_CASE(TstDisks, aLinuxMachine)
UPDRAFT_CASE(TstDisks, thisMachine)
