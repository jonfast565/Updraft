// The security posture facts: every OS's parser on made-up output (complete, odd, translated, empty, cut off), the
// collectors on fake tools and a fake root folder, and the worker that runs them. A value is never "on" or "off" by guess.
#include "updraft/agent/BlockDevices.h"
#include "updraft/agent/PostureCollector.h"
#include "updraft/agent/PostureRunner.h"
#include "updraft/agent/TelemetryCollector.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Text.h"
#include "updraft/io/EventLoop.h"

#include "Files.h"
#include "Test.h"

#include <chrono>
#include <map>
#include <set>
#include <thread>

using namespace updraft;
using namespace updraft::agent;
using P = PostureParser;
using Outcome = base::Process::Outcome;

namespace
{

// "on", "3", or "?output" for an unknown with its reason.
std::string said(const PostureFact& f)
{
    if (!f.known())
    {
        return "?" + f.reason;
    }

    return f.value.isNumber() ? std::to_string(f.value.asInt()) : f.value.asString();
}

Outcome printed(std::string text, int exitCode = 0)
{
    Outcome o;
    o.started = true;
    o.exitCode = exitCode;
    o.output = std::move(text);
    return o;
}

const std::string kFileVaultOn = "FileVault is On.\n";
const std::string kFirewallOn = "Firewall is enabled. (State = 1) \n";
const std::string kSipOn = "System Integrity Protection status: enabled.\n";
const std::string kGatekeeperOn = "assessments enabled\n";
const std::string kApt =
    "NOTE: This is only a simulation!\n      apt-get needs root privileges for real execution.\nReading package lists...\n"
    "The following packages will be upgraded:\n  libc6 openssl\n2 upgraded, 1 newly installed, 0 to remove and 4 not upgraded.\n"
    "Inst libc6 [2.36-9] (2.36-10 Debian:12/stable [arm64])\nInst openssl [3.0.1] (3.0.2 Debian:12/stable [arm64])\n"
    "Inst linux-image-6.1 (6.1.9 Debian:12/stable [arm64])\nConf libc6 (2.36-10 Debian:12/stable [arm64])\n";
const std::string kNftDrop =
    "table ip6 filter {\n\tchain INPUT {\n\t\ttype filter hook input priority filter; policy accept;\n\t}\n}\n"
    "table inet filter {\n\tset allowed {\n\t\ttype ipv4_addr\n\t\telements = { 192.0.2.1,\n\t\t\t     192.0.2.2 }\n\t}\n\n"
    "\tchain input {\n\t\ttype filter hook input priority filter; policy drop;\n\t\ttcp dport { 22, 443 } accept\n\t}\n}\n";

// A folder that stands in for / on a Linux machine, and tools that answer from a table.
class FakeLinux
{
public:
    FakeLinux& file(const std::string& path, const std::string& text = {})
    {
        const std::string full = m_dir.filePath(path);
        base::Fs::makeDirs(full.substr(0, full.find_last_of('/')));
        base::Fs::writeFileAtomic(full, text);
        return *this;
    }

    FakeLinux& tool(const std::string& program, const std::string& args, Outcome answer)
    {
        file(program.substr(1));
        m_answers[program + " " + args] = std::move(answer);
        return *this;
    }

    std::map<std::string, std::string> collect()
    {
        const auto exec = [this](const std::string& program, const std::vector<std::string>& args)
        {
            const std::string line = program + " " + base::Text::join(args, " ");
            m_ran.insert(line);
            const auto it = m_answers.find(line);
            return it == m_answers.end() ? Outcome{} : it->second;
        };

        std::map<std::string, std::string> out;

        const Posture p = PostureCollector::fromRoot(m_dir.path(), exec);
        for (const auto& [key, fact] : p.facts)
        {
            out[key] = said(fact);
        }

        return out;
    }

    std::string fact(const std::string& key) { return collect()[key]; }

    const std::set<std::string>& ran() const { return m_ran; }

    std::string root() const { return m_dir.path(); }

private:
    test::TempDir m_dir;
    std::map<std::string, Outcome> m_answers;
    std::set<std::string> m_ran;
};

std::string mountinfo(const std::string& number, const std::string& type, const std::string& source)
{
    return "22 1 0:21 / /proc rw shared:5 - proc proc rw\n29 1 " + number + " / / rw,relatime shared:1 - " + type +
           " " + source + " rw\n31 29 0:5 / /dev rw - devtmpfs udev rw\n";
}

} // namespace

class TstPosture
{
public:
    void macParsers()
    {
        struct Case
        {
            PostureFact (*parse)(std::string_view);
            std::string text, want;
        };

        const std::vector<Case> cases =
        {
            {
                &P::fileVault,
                kFileVaultOn,
                "on"
            },
            {
                &P::fileVault,
                "FileVault is Off.\n",
                "off"
            },
            {
                &P::fileVault,
                "FileVault is Off, but will be enabled after the next restart.\n",
                "off"
            },
            {
                &P::fileVault,
                "FileVault is Off.\nDeferred enablement appears to be active for user 'someone'.\n",
                "off"
            },
            {
                &P::fileVault,
                "FileVault is On.\nEncryption in progress: Percent completed = 41.2\n",
                "off"
            },
            {
                &P::fileVault,
                "FileVault is On.\nDecryption in progress: Pending\n",
                "off"
            },
            {
                &P::fileVault,
                "FileVault is On, but needs to be restarted to finish.\n",
                "?in-progress"
            },
            {
                &P::fileVault,
                "FileVault is On.\nSomething newer.\n",
                "?output"
            },
            {
                &P::fileVault,
                "FileVault is On",
                "?output"
            },
            {
                &P::fileVault,
                "FileVault is O",
                "?output"
            },
            {
                &P::fileVault,
                "FileVault ist aktiviert.\n",
                "?output"
            },
            {
                &P::fileVault,
                "",
                "?output"
            },
            {
                &P::macFirewall,
                kFirewallOn,
                "on"
            },
            {
                &P::macFirewall,
                "Firewall is enabled. (State = 2)\n",
                "on"
            },
            {
                &P::macFirewall,
                "Firewall is set to block all non-essential incoming connections. (State = 2)\n",
                "on"
            },
            {
                &P::macFirewall,
                "Firewall is disabled. (State = 0)\n",
                "off"
            },
            {
                &P::macFirewall,
                "Die Firewall ist deaktiviert. (State = 0)\n",
                "off"
            }, // the number is not translated
            {
                &P::macFirewall,
                "Firewall is disabled. (State = 1)\n",
                "?output"
            },     // contradicts itself
            {
                &P::macFirewall,
                "Firewall is enabled. (State = 7)\n",
                "?output"
            },
            {
                &P::macFirewall,
                "Firewall is enabled.\n",
                "?output"
            },
            {
                &P::macFirewall,
                "Firewall is enabled. (State = 1",
                "?output"
            },
            {
                &P::macFirewall,
                "Previous configuration detected that the managed firewall is disabled.\n",
                "?output"
            },
            {
                &P::macFirewall,
                "",
                "?output"
            },
            {
                &P::sip,
                kSipOn,
                "on"
            },
            {
                &P::sip,
                "System Integrity Protection status: enabled (Apple Internal).\n",
                "on"
            },
            {
                &P::sip,
                "System Integrity Protection status: disabled.\n",
                "off"
            },
            {
                &P::sip,
                "System Integrity Protection status: unknown (Custom Configuration).\n\nConfiguration:\n\tKext Signing: disabled\n",
                "?custom"
            },
            {
                &P::sip,
                "System Integrity Protection status: enabled (Custom Configuration).\n\nConfiguration:\n\tKext Signing: disabled\n",
                "?custom"
            },
            {
                &P::sip,
                "System Integrity Protection status: enabled.\nConfiguration:\n\tKext Signing: disabled\n",
                "?output"
            },
            {
                &P::sip,
                "System Integrity Protection status: en",
                "?output"
            },
            {
                &P::sip,
                "Statut de la protection : activée.\n",
                "?output"
            },
            {
                &P::sip,
                "",
                "?output"
            },
            {
                &P::gatekeeper,
                kGatekeeperOn,
                "on"
            },
            {
                &P::gatekeeper,
                "assessments enabled\ndeveloper id disabled\n",
                "on"
            },
            {
                &P::gatekeeper,
                "assessments disabled\n",
                "off"
            },
            {
                &P::gatekeeper,
                "assessments enab",
                "?output"
            },
            {
                &P::gatekeeper,
                "assessments enabled\nbut not really\n",
                "?output"
            },
            {
                &P::gatekeeper,
                "\n\n",
                "?output"
            },
        };

        for (const Case& c : cases)
        {
            REQUIRE_MESSAGE(said(c.parse(c.text)) == c.want,
                            (c.text + " -> " + said(c.parse(c.text)) + ", wanted " + c.want).c_str());
        }
    }

    void linuxParsers()
    {
        const auto root =
            P::rootMount(mountinfo("8:1", "ext4", "/dev/sda1") + mountinfo("253:0", "xfs", "/dev/mapper/root"));
        REQUIRE(root);
        UPDRAFT_COMPARE(root->device + " " + root->type + " " + root->source,
                        std::string("253:0 xfs /dev/mapper/root")); // the last one covers the first
        REQUIRE(!P::rootMount(""));
        REQUIRE(!P::rootMount("29 1 8:1 / / rw,relatime shared:1 -"));
        REQUIRE(!P::rootMount("29 1 8:1 / /home rw - ext4 /dev/sda1 rw"));

        UPDRAFT_COMPARE(said(P::secureBootVariable(std::string("\x06\0\0\0\x01", 5))), std::string("on"));
        UPDRAFT_COMPARE(said(P::secureBootVariable(std::string("\x06\0\0\0\0", 5))), std::string("off"));

        for (const std::string& bad :
        {
            std::string(), std::string("\x06\0\0\0", 4), std::string("\x06\0\0\0\x02", 5),
            std::string("\x06\0\0\0\x01\x01", 6)
        })
        {
            UPDRAFT_COMPARE(said(P::secureBootVariable(bad)), std::string("?output"));
        }

        REQUIRE(P::ufwEnabled("# comment\nENABLED=yes\nLOGLEVEL=low\n") == true);
        REQUIRE(P::ufwEnabled("ENABLED=no\n") == false);
        REQUIRE(!P::ufwEnabled("#ENABLED=yes\n"));
        REQUIRE(!P::ufwEnabled("ENABLED=ja\n"));

        UPDRAFT_COMPARE(
            said(P::needsRestarting(
                1,
                "Core libraries or services have been updated since boot-up:\n  * kernel\n\nReboot is required to fully utilize these updates.\n")),
            std::string("yes"));
        UPDRAFT_COMPARE(
            said(P::needsRestarting(
                0,
                "No core libraries or services have been updated since boot-up.\nReboot should not be necessary.\n")),
            std::string("no"));
        UPDRAFT_COMPARE(said(P::needsRestarting(1, "Error: no such command\n")),
                        std::string("?output")); // 1 is also failure
        UPDRAFT_COMPARE(said(P::needsRestarting(0, "")), std::string("?output"));
        UPDRAFT_COMPARE(said(P::needsRestarting(0, "Reboot is required")), std::string("?output"));

        UPDRAFT_COMPARE(said(P::aptSimulation(kApt)), std::string("6"));
        UPDRAFT_COMPARE(
            said(P::aptSimulation(
                "Reading package lists...\n0 upgraded, 0 newly installed, 0 to remove and 0 not upgraded.\n")),
            std::string("0"));
        UPDRAFT_COMPARE(said(P::aptSimulation("0 upgraded, 0 newly installed, 0 to remove and 4 not upgraded.\n")),
                        std::string("4")); // held back, still waiting
        UPDRAFT_COMPARE(said(P::aptSimulation(kApt.substr(0, kApt.find("Inst openssl")))),
                        std::string("?output")); // cut off
        UPDRAFT_COMPARE(
            said(P::aptSimulation("2 aktualisiert, 0 neu installiert, 0 zu entfernen und 0 nicht aktualisiert.\n")),
            std::string("?output"));
        UPDRAFT_COMPARE(said(P::aptSimulation("")), std::string("?output"));

        const std::string dnf =
            "Last metadata expiration check: 0:12:33 ago on Mon 21 Dec 2026.\n\nkernel.aarch64    6.12.4-1.fc43   updates\n"
            "a-package-with-a-very-long-name.noarch\n                  1.2-3.fc43      updates\nObsoleting Packages\nnew.noarch  2-1  updates\n    old.noarch 1-1 @System\n";
        UPDRAFT_COMPARE(said(P::dnfCheckUpdate(100, dnf)), std::string("2"));
        UPDRAFT_COMPARE(said(P::dnfCheckUpdate(0, "Last metadata expiration check: 0:12:33 ago on Mon 21 Dec 2026.\n")),
                        std::string("0"));
        UPDRAFT_COMPARE(said(P::dnfCheckUpdate(100, "")), std::string("?output"));
        UPDRAFT_COMPARE(said(P::dnfCheckUpdate(0, dnf)), std::string("?output"));
        UPDRAFT_COMPARE(said(P::dnfCheckUpdate(1, "Error: Cache-only enabled but no cache for 'fedora'\n")),
                        std::string("?stale"));
        UPDRAFT_COMPARE(said(P::dnfCheckUpdate(0, "Ignoring repositories: updates\n")), std::string("?stale"));

        REQUIRE(P::bootSeconds("cpu  1 2 3 4\nbtime 1700000000\nprocesses 5\n") == 1700000000);

        for (const char* bad :
             { "", "btime \n", "btime x\n", "btime -5\n", "xbtime 5\n", "btime 99999999999999999999\n" })
        {
            REQUIRE(!P::bootSeconds(bad));
        }
    }

    void nftablesRulesets()
    {
        const auto chain = [](const std::string& family, const std::string& policy, const std::string& rules)
        {
            return "table " + family + " t {\n\tchain c {\n\t\ttype filter hook input priority 0; policy " + policy +
                   ";\n" + rules + "\t}\n}\n";
        };

        const std::vector<std::pair<std::string, std::string>> cases =
        {
            {
                kNftDrop,
                "on"
            },
            {
                "",
                "off"
            },
            {
                chain("ip", "accept", ""),
                "off"
            },
            {
                chain("ip6", "drop", ""),
                "off"
            }, // IPv4 stays open
            {
                chain("ip", "drop", ""),
                "on"
            },
            {
                chain("inet", "accept", "\t\tct state established accept\n\t\tcounter packets 5 bytes 300 drop\n"),
                "on"
            },
            {
                chain("inet", "accept", "\t\ttcp dport 22 accept\n\t\treject with icmpx admin-prohibited\n"),
                "on"
            },
            {
                chain("inet", "accept", "\t\ttcp dport 22 ip saddr @banned reject\n"),
                "?rules"
            }, // a ban list is not a firewall
            {
                chain("inet", "accept", "\t\tjump elsewhere\n"),
                "?rules"
            },
            {
                chain("ip", "drop", "\t\taccept\n"),
                "?rules"
            }, // lets everything in before the policy
            {
                chain("ip", "drop", "\t\tcounter packets 5 bytes 300 accept\n"),
                "?rules"
            },
            {
                chain("ip", "accept", "\t\taccept\n\t\tdrop\n"),
                "?rules"
            },
            {
                chain("ip", "accept", "\t\tiif \"lo\" accept\n\t\tdrop\n\t\taccept\n"),
                "on"
            },
            {
                chain("inet", "accept", "\t\tjump elsewhere\n") + chain("ip", "drop", ""),
                "on"
            },
            {
                "table ip nat {\n\tchain PREROUTING {\n\t\ttype nat hook prerouting priority dstnat; policy accept;\n\t}\n}\n",
                "off"
            },
            {
                "# Warning: table ip filter is managed by iptables-nft, do not touch!\n" + chain("ip", "drop", ""),
                "on"
            },
            {
                kNftDrop.substr(0, kNftDrop.size() - 3),
                "?output"
            }, // cut off
            {
                "}\n",
                "?output"
            },
            {
                "something else\n",
                "?output"
            },
        };

        for (const auto& [text, want] : cases)
        {
            REQUIRE_MESSAGE(said(P::nftRuleset(text)) == want,
                            (text + " -> " + said(P::nftRuleset(text)) + ", wanted " + want).c_str());
        }
    }

    void windowsValues()
    {
        UPDRAFT_COMPARE(said(P::bitLocker(1)), std::string("on"));
        UPDRAFT_COMPARE(said(P::bitLocker(0)), std::string("off"));
        UPDRAFT_COMPARE(said(P::bitLocker(2)), std::string("?output"));
        UPDRAFT_COMPARE(said(P::bitLocker(std::nullopt)), std::string("?failed"));
        UPDRAFT_COMPARE(said(P::windowsFirewall(true, true, true)), std::string("on"));
        UPDRAFT_COMPARE(said(P::windowsFirewall(true, false, true)), std::string("off"));
        UPDRAFT_COMPARE(said(P::windowsFirewall(true, std::nullopt, true)), std::string("?failed"));
        UPDRAFT_COMPARE(said(P::windowsFirewall(false, std::nullopt, true)), std::string("off"));
        UPDRAFT_COMPARE(said(P::windowsSecureBoot(1, false)), std::string("on"));
        UPDRAFT_COMPARE(said(P::windowsSecureBoot(0, false)), std::string("off"));
        UPDRAFT_COMPARE(said(P::windowsSecureBoot(std::nullopt, true)), std::string("off"));
        UPDRAFT_COMPARE(said(P::windowsSecureBoot(std::nullopt, false)), std::string("?unsupported"));
        UPDRAFT_COMPARE(said(P::windowsSecureBoot(5, false)), std::string("?output"));
    }

    // The Mac's four tools by absolute path and nothing else; how a tool ended decides the reason.
    void macCollector()
    {
        const std::string kPlist = " raw -o - /Library/Preferences/com.apple.SoftwareUpdate.plist";
        const std::string kCount = "/usr/bin/plutil -extract RecommendedUpdates" + kPlist,
                          kChecked = "/usr/bin/plutil -extract LastSuccessfulDate" + kPlist;
        const auto now = *base::Time::parseIso("2026-12-22T10:00:00Z");

        std::map<std::string, Outcome> answers =
        {
            {
                "/usr/bin/fdesetup status",
                printed(kFileVaultOn)
            },
            {
                "/usr/libexec/ApplicationFirewall/socketfilterfw --getglobalstate",
                printed(kFirewallOn)
            },
            {
                "/usr/bin/csrutil status",
                printed(kSipOn)
            },
            {
                "/usr/sbin/spctl --status",
                printed("assessments disabled\n", 1)
            },
            {
                kCount,
                printed("2\n")
            },
            {
                kChecked,
                printed("2026-12-20T10:00:00Z\n")
            }
        };

        std::vector<std::string> ran;
        const auto exec = [&](const std::string& program, const std::vector<std::string>& args)
        {
            ran.push_back(program + " " + base::Text::join(args, " "));
            return answers.at(ran.back());
        };

        Posture p = PostureCollector::mac(exec, std::nullopt, now);
        UPDRAFT_COMPARE(ran.size(), 6);
        UPDRAFT_COMPARE(said(p.facts["security.disk_encryption"]), std::string("on"));
        UPDRAFT_COMPARE(said(p.facts["security.firewall"]), std::string("on"));
        UPDRAFT_COMPARE(said(p.facts["security.sip"]), std::string("on"));
        UPDRAFT_COMPARE(said(p.facts["security.gatekeeper"]), std::string("off"));

        for (const char* f : { "security.secure_boot", "os.reboot_pending" })
        {
            UPDRAFT_COMPARE(said(p.facts[f]), std::string("?unsupported"));
        }

        const auto updates = [&](const Outcome& count, const std::string& checked)
        {
            answers[kCount] = count;
            answers[kChecked] = printed(checked);
            return PostureCollector::mac(exec, std::nullopt, now).facts["os.updates_pending"];
        };

        UPDRAFT_COMPARE(p.facts["os.updates_pending"].value.asNumber(), 2.0);
        UPDRAFT_COMPARE(updates(printed("0\n"), "2026-12-20T10:00:00Z\n").value.asNumber(), 0.0);
        UPDRAFT_COMPARE(updates(printed("0\n"), "2026-12-01T10:00:00Z\n").reason, std::string("stale"));
        UPDRAFT_COMPARE(updates(printed("no value\n", 1), "2026-12-20T10:00:00Z\n").reason,
                        std::string("output")); // never 0
        UPDRAFT_COMPARE(updates(printed("0\n"), "yesterday\n").reason, std::string("output"));

        const auto ending = [&](const std::function<void(Outcome&)>& change)
        {
            Outcome o = printed(kFileVaultOn); // text that would read as "on"
            change(o);
            answers["/usr/bin/fdesetup status"] = o;
            return said(PostureCollector::mac(exec, std::nullopt).facts["security.disk_encryption"]);
        };

        UPDRAFT_COMPARE(ending(
                            [](Outcome& o)
                            {
                                o.started = false;
                            }),
                        std::string("?no-tool"));
        UPDRAFT_COMPARE(ending(
                            [](Outcome& o)
                            {
                                o.timedOut = true;
                            }),
                        std::string("?timeout"));
        UPDRAFT_COMPARE(ending(
                            [](Outcome& o)
                            {
                                o.cancelled = true;
                            }),
                        std::string("?stopped"));
        UPDRAFT_COMPARE(ending(
                            [](Outcome& o)
                            {
                                o.outputTooLarge = true;
                            }),
                        std::string("?output"));
        UPDRAFT_COMPARE(ending(
                            [](Outcome& o)
                            {
                                o.crashed = true;
                            }),
                        std::string("?failed"));
        UPDRAFT_COMPARE(ending(
                            [](Outcome& o)
                            {
                                o.exitCode = 3;
                            }),
                        std::string("?failed"));
        UPDRAFT_COMPARE(ending(
                            [](Outcome& o)
                            {
                                o.exitCode = 1;
                                o.output = "fdesetup: Operation not permitted\n";
                            }),
                        std::string("?permission"));
    }

    void linuxDiskEncryption()
    {
        const auto fact = [](const std::string& mount, const std::map<std::string, std::string>& files)
        {
            FakeLinux os;
            os.file("proc/self/mountinfo", mount);

            for (const auto& [path, text] : files)
            {
                os.file("sys/" + path, text);
            }

            return os.fact("security.disk_encryption");
        };

        const std::string ext4 = mountinfo("253:1", "ext4", "/dev/mapper/vg-root");

        // a logical volume on one LUKS partition; then on two, one of them in the clear
        std::map<std::string, std::string> lvm =
        {
            {
                "block/sda/dev",
                "8:0\n"
            },
            {
                "block/sda/sda2/dev",
                "8:2\n"
            },
            {
                "block/sda/sda2/partition",
                "2\n"
            },
            {
                "block/dm-0/dev",
                "253:0\n"
            },
            {
                "block/dm-0/dm/uuid",
                "CRYPT-LUKS2-0123-luks\n"
            },
            {
                "block/dm-0/slaves/sda2",
                ""
            },
            {
                "block/dm-1/dev",
                "253:1\n"
            },
            {
                "block/dm-1/dm/uuid",
                "LVM-abc\n"
            },
            {
                "block/dm-1/dm/name",
                "vg-root\n"
            },
            {
                "block/dm-1/slaves/dm-0",
                ""
            }
        };

        UPDRAFT_COMPARE(fact(ext4, lvm), std::string("on"));
        auto mixed = lvm;
        mixed["block/sdb/dev"] = "8:16\n";
        mixed["block/dm-1/slaves/sdb"] = "";
        UPDRAFT_COMPARE(fact(ext4, mixed), std::string("off"));
        auto plain = lvm;
        plain["block/dm-0/dm/uuid"] = "CRYPT-PLAIN-luks\n"; // may be keyed with anything
        UPDRAFT_COMPARE(fact(ext4, plain), std::string("?unsupported"));
        plain["block/dm-0/dm/uuid"] = "CRYPT-VERITY-root\n"; // signed, not encrypted
        UPDRAFT_COMPARE(fact(ext4, plain), std::string("off"));
        UPDRAFT_COMPARE(fact(mountinfo("8:2", "ext4", "/dev/sda2"), lvm), std::string("off"));

        // btrfs: the mount has no device number of its own, and every member counts
        const std::string btrfs = mountinfo("0:32", "btrfs", "/dev/mapper/vg-root");
        UPDRAFT_COMPARE(fact(btrfs, lvm), std::string("?unsupported")); // its members are not known
        lvm["fs/btrfs/u1/devices/dm-1"] = "";
        UPDRAFT_COMPARE(fact(btrfs, lvm), std::string("on"));
        lvm["fs/btrfs/u1/devices/sda2"] = "";
        UPDRAFT_COMPARE(fact(btrfs, lvm), std::string("off"));

        UPDRAFT_COMPARE(fact(mountinfo("0:40", "overlay", "overlay"), lvm), std::string("?unsupported")); // a container
        UPDRAFT_COMPARE(fact(mountinfo("0:41", "zfs", "rpool/ROOT"), lvm), std::string("?unsupported"));
        UPDRAFT_COMPARE(fact(mountinfo("7:0", "ext4", "/dev/loop0"), { { "block/loop0/dev", "7:0\n" } }),
                        std::string("?unsupported"));
        UPDRAFT_COMPARE(fact("garbage", lvm), std::string("?output"));
        // a loop in the tree ends
        UPDRAFT_COMPARE(fact(ext4, { { "block/dm-1/dev", "253:1\n" }, { "block/dm-1/slaves/dm-1", "" } }),
                        std::string("?unsupported"));
    }

    void linuxFirewall()
    {
        const auto stopped = printed("inactive\n", 3);
        const std::string nft = "/usr/sbin/nft", ctl = "/usr/bin/systemctl";

        {
            FakeLinux os;
            UPDRAFT_COMPARE(os.fact("security.firewall"), std::string("?no-tool")); // nothing to ask is not "off"
            os.tool(ctl, "is-active firewalld.service", printed("active\n"));
            UPDRAFT_COMPARE(os.fact("security.firewall"), std::string("on"));
        }

        {
            FakeLinux os;
            os.tool(ctl, "is-active firewalld.service", stopped)
                .tool(ctl, "is-active ufw.service", printed("active\n"))
                .file("etc/ufw/ufw.conf", "ENABLED=yes\n");
            UPDRAFT_COMPARE(os.fact("security.firewall"), std::string("on"));
            os.file("etc/ufw/ufw.conf", "ENABLED=no\n")
                .tool(nft, "list ruleset", printed("")); // its service runs, but it is turned off
            UPDRAFT_COMPARE(os.fact("security.firewall"), std::string("off"));
            os.file("proc/net/ip_tables_names", "nat\nfilter\n"); // older iptables rules nft does not show
            UPDRAFT_COMPARE(os.fact("security.firewall"), std::string("?rules"));
            os.tool(nft, "list ruleset", printed(kNftDrop));
            UPDRAFT_COMPARE(os.fact("security.firewall"), std::string("on"));
            os.tool(nft, "list ruleset",
                    printed("Operation not permitted (you must be root)\nnetlink: Error: cache initialization failed\n",
                            1));
            UPDRAFT_COMPARE(os.fact("security.firewall"), std::string("?permission"));
        }
    }

    void linuxBootRestartAndUpdates()
    {
        FakeLinux os;
        auto facts = os.collect();
        UPDRAFT_COMPARE(facts["security.secure_boot"], std::string("?unsupported"));
        UPDRAFT_COMPARE(facts["os.reboot_pending"], std::string("?unsupported")); // a missing file alone is not "no"
        UPDRAFT_COMPARE(facts["os.updates_pending"], std::string("?unsupported"));
        REQUIRE(!facts.contains("security.sip")); // Mac facts do not apply here
        REQUIRE(!facts.contains("security.gatekeeper"));

        os.file("sys/firmware/efi/efivars/SecureBoot-8be4df61-93ca-11d2-aa0d-00e098032b8c",
                std::string("\x06\0\0\0\x01", 5));
        UPDRAFT_COMPARE(os.fact("security.secure_boot"), std::string("on"));

        os.file("usr/share/update-notifier/notify-reboot-required");
        UPDRAFT_COMPARE(os.fact("os.reboot_pending"), std::string("no"));
        os.tool("/usr/bin/needs-restarting", "-r", printed("Reboot is required to fully utilize these updates.\n", 1));
        UPDRAFT_COMPARE(os.fact("os.reboot_pending"), std::string("yes"));
        FakeLinux debian;
        debian.file("run/reboot-required", "*** System restart required ***\n");
        UPDRAFT_COMPARE(debian.fact("os.reboot_pending"), std::string("yes"));

        const std::string apt = "-s -o Debug::NoLocking=1 dist-upgrade";
        debian.tool("/usr/bin/apt-get", apt, printed(kApt));
        UPDRAFT_COMPARE(debian.fact("os.updates_pending"),
                        std::string("?stale")); // no package lists: a count would be a guess
        debian.file("var/lib/apt/lists/lock");  // a folder just cleaned: new, but nothing in it to compare with
        UPDRAFT_COMPARE(debian.fact("os.updates_pending"), std::string("?stale"));
        debian.file("var/lib/apt/lists/deb_Packages");
        UPDRAFT_COMPARE(debian.fact("os.updates_pending"), std::string("6"));
        debian.tool("/usr/bin/apt-get", apt, printed("E: broken\n", 100));
        UPDRAFT_COMPARE(debian.fact("os.updates_pending"), std::string("?failed"));

        FakeLinux fedora;
        fedora.tool("/usr/bin/dnf", "-C check-update", printed("kernel.aarch64 6.12 updates\n", 100));
        UPDRAFT_COMPARE(fedora.fact("os.updates_pending"), std::string("?stale"));
        fedora.file("var/cache/libdnf5/updates-1/repodata/repomd.xml", "<repomd/>");
        UPDRAFT_COMPARE(fedora.fact("os.updates_pending"), std::string("1"));

        for (const std::string& line : fedora.ran())
        {
            REQUIRE_MESSAGE(line.front() == '/', line.c_str()); // never looked up in PATH
        }
    }

    // As sent: "unknown" with its reason, a known value with none, and the last start as an age.
    void factsAsSent()
    {
        Posture p;

        p.facts =
        {
            {
                "security.firewall",
                PostureFact::onOff(false)
            },
            {
                "security.sip",
                PostureFact::unknown("custom")
            },
            {
                "os.updates_pending",
                PostureFact::of(3)
            }
        };

        const base::TimePoint now = base::Time::now();
        p.bootedAt = now - std::chrono::hours(2);
        const base::Json o = p.toJson(now);
        UPDRAFT_COMPARE(o["security.firewall"].asString(), std::string("off"));
        REQUIRE(!o.contains("security.firewall.reason"));
        UPDRAFT_COMPARE(o["security.sip"].asString() + " " + o["security.sip.reason"].asString(),
                        std::string("unknown custom"));
        UPDRAFT_COMPARE(o["os.updates_pending"].asInt(), 3);
        UPDRAFT_COMPARE(o["os.last_boot"].asInt(), 7200);
        UPDRAFT_COMPARE(p.toJson(now - std::chrono::hours(3))["os.last_boot"].asString(),
                        std::string("unknown")); // the clock went back
        p.bootedAt.reset();
        UPDRAFT_COMPARE(p.toJson(now)["os.last_boot.reason"].asString(), std::string("failed"));
    }

    // The two opt-ins are separate: each sends only its own facts, and posture without its opt-in is dropped.
    void eachOptInSendsItsOwnFacts()
    {
        const test::TempDir dir;
        AgentConfig cfg;
        cfg.stateDir = dir.path();
        TelemetryCollector::Inputs in;
        in.posture = base::Json().set("security.firewall", "on");
        const auto sent = [&](bool telemetry, bool posture)
        {
            cfg.report.telemetry = telemetry;
            cfg.report.posture = posture;
            const base::Json f = TelemetryCollector::collect(cfg, in)["facts"];
            return std::string(f.contains("agent.version") ? "telemetry " : "") +
                   (f.contains("security.firewall") ? "posture" : "");
        };

        UPDRAFT_COMPARE(sent(true, false), std::string("telemetry "));
        UPDRAFT_COMPARE(sent(true, true), std::string("telemetry posture"));
        UPDRAFT_COMPARE(sent(false, true), std::string("posture"));
    }

    // Collected off the loop, once, then again only after hours.
    void runnerCollectsRarelyAndOffTheLoop()
    {
        io::EventLoop loop;
        int collected = 0, ready = 0;
        const std::thread::id here = std::this_thread::get_id();
        bool elsewhere = false;
        PostureRunner r(
            loop,
            [&]
            {
                ++ready;
                loop.stop();
            },
            [&](const PostureCollector::Cancelled&)
            {
                ++collected;
                elsewhere = std::this_thread::get_id() != here;
                Posture p;
                p.facts["security.firewall"] = PostureFact::onOff(true);
                return p;
            });
        const base::TimePoint now = base::Time::now();
        UPDRAFT_COMPARE(r.facts(now).size(), 0);
        REQUIRE(!r.refresh(now));
        REQUIRE(!r.refresh(now)); // one at a time
        loop.run();
        UPDRAFT_COMPARE(collected, 1);
        UPDRAFT_COMPARE(ready, 1);
        REQUIRE(elsewhere);
        REQUIRE(r.refresh(base::Time::now() + std::chrono::hours(1)));
        UPDRAFT_COMPARE(r.facts(now)["security.firewall"].asString(), std::string("on"));
        REQUIRE(!r.refresh(base::Time::now() + std::chrono::hours(7)));
        loop.run();
        UPDRAFT_COMPARE(collected, 2);
    }

    // Going away while a tool runs stops it instead of waiting for it, and nothing is called afterwards.
    void runnerStopsWithItsOwner()
    {
        io::EventLoop loop;
        bool called = false, sawCancel = false;

        {
            PostureRunner r(
                loop,
                [&]
                {
                    called = true;
                },
                [&](const PostureCollector::Cancelled& cancelled)
                {
                    for (int i = 0; i < 1000 && !cancelled(); ++i)
                    {
                        std::this_thread::sleep_for(std::chrono::milliseconds(10));
                    }

                    sawCancel = cancelled();
                    return Posture{};
                });
            r.refresh(base::Time::now());
        }

        REQUIRE(sawCancel);
        loop.post(
            [&]
            {
                loop.stop();
            });
        loop.run();
        REQUIRE(!called);
    }

    // This machine's own answers are well formed. Which they are is nobody's business: a failure must not print them.
    void liveAnswersAreWellFormed()
    {
        const base::Json facts = PostureCollector::collect({}).toJson(base::Time::now());

        const std::set<std::string> words = { "on", "off", "yes", "no", "unknown" };
        for (const auto& [key, v] : facts.object())
        {
            const bool reason = key.ends_with(".reason");
            const bool ok = reason         ? v.isString() && !v.asString().empty()
                            : v.isNumber() ? v.asNumber() >= 0
                                           : words.contains(v.asString()) ||
                                                 (key == "os.updates_waiting" &&
                                                  (v.asString() == "none" || v.asString().starts_with("KB")));
            REQUIRE_MESSAGE(ok, key.c_str());
        }

        REQUIRE(facts.contains("os.last_boot"));

#ifdef __APPLE__
        for (const char* f : { "security.sip", "security.gatekeeper", "security.disk_encryption", "security.firewall" })
        {
            REQUIRE(facts.contains(f));
        }
#endif
    }
};

UPDRAFT_CASE(TstPosture, macParsers)
UPDRAFT_CASE(TstPosture, linuxParsers)
UPDRAFT_CASE(TstPosture, nftablesRulesets)
UPDRAFT_CASE(TstPosture, windowsValues)
UPDRAFT_CASE(TstPosture, macCollector)
UPDRAFT_CASE(TstPosture, linuxDiskEncryption)
UPDRAFT_CASE(TstPosture, linuxFirewall)
UPDRAFT_CASE(TstPosture, linuxBootRestartAndUpdates)
UPDRAFT_CASE(TstPosture, factsAsSent)
UPDRAFT_CASE(TstPosture, eachOptInSendsItsOwnFacts)
UPDRAFT_CASE(TstPosture, runnerCollectsRarelyAndOffTheLoop)
UPDRAFT_CASE(TstPosture, runnerStopsWithItsOwner)
UPDRAFT_CASE(TstPosture, liveAnswersAreWellFormed)
