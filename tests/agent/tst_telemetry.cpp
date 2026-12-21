// Telemetry facts and fleet commands without Qt: the OS strings match what QSysInfo said (rules are written against
// them), and a verified command reaches only the agent's normal operations.
#include "updraft/agent/CommandExecutor.h"
#include "updraft/agent/GuestProbe.h"
#include "updraft/base/Fs.h"
#include "updraft/agent/TelemetryCollector.h"
#include "updraft/base/OsVersion.h"
#include "updraft/base/Platform.h"
#include "updraft/base/Text.h"

#include "Files.h"
#include "Test.h"

#include <map>

using namespace updraft;
using namespace updraft::agent;
using base::OsVersion;
using base::Text;

namespace {
class FakeTarget : public CommandTarget {
public:
    std::vector<std::string> calls;
    std::string deferral;
    bool ok = true;
    void checkNow() override { calls.push_back("check"); }
    void setPaused(bool p) override { calls.push_back(p ? "pause" : "resume"); }
    std::string deferralReason() const override { return deferral; }
    std::vector<std::string> productNames() const override { return {"app"}; }
    void acceptLicense(const std::string &p, const std::string &l) override { calls.push_back("licence " + p + " " + l); }
    bool install(const std::string &p, const std::string &v) override { calls.push_back("install " + p + " " + v); return ok; }
    bool rollback(const std::string &p, const std::string &v) override { calls.push_back("rollback " + p + " " + v); return ok; }
};
} // namespace

class TstTelemetry {
public:
    // The hypervisor from DMI, and its guest tools from the running processes, read from a fake root.
    void guestFactsFromAFakeRoot()
    {
        const auto tree = [](const std::map<std::string, std::string> &files) {
            auto dir = std::make_unique<::updraft::test::TempDir>();
            for (const auto &[path, text] : files) {
                ::updraft::base::Fs::makeDirs(dir->filePath(path.substr(0, path.find_last_of('/'))));
                ::updraft::base::Fs::writeFileAtomic(dir->filePath(path), text);
            }
            return dir;
        };
        const std::string flags = "processor : 0\nflags : fpu vme sse2\n";
        const auto fusion = tree({{"sys/class/dmi/id/sys_vendor", "VMware, Inc.\n"}, {"sys/class/dmi/id/product_name", "VMware20,1\n"},
                                  {"proc/1/comm", "systemd\n"}, {"proc/412/comm", "vmtoolsd\n"}, {"proc/cpuinfo", "processor : 0\n"}});
        auto f = GuestProbe::fromRoot(fusion->path());
        UPDRAFT_COMPARE(f.hypervisor, std::string("vmware"));
        UPDRAFT_COMPARE(f.guestTools, std::string("running"));
        const auto utm = tree({{"sys/class/dmi/id/sys_vendor", "QEMU\n"}, {"sys/class/dmi/id/product_name", "QEMU Virtual Machine\n"},
                               {"proc/1/comm", "systemd\n"}});
        f = GuestProbe::fromRoot(utm->path());
        UPDRAFT_COMPARE(f.hypervisor, std::string("qemu"));
        UPDRAFT_COMPARE(f.guestTools, std::string("absent"));
        // a physical x86 machine: no hypervisor flag
        const auto metal = tree({{"sys/class/dmi/id/sys_vendor", "Dell Inc.\n"}, {"proc/cpuinfo", flags}, {"proc/1/comm", "init\n"}});
        f = GuestProbe::fromRoot(metal->path());
        UPDRAFT_COMPARE(f.hypervisor, std::string("none"));
        UPDRAFT_COMPARE(f.guestTools, std::string("absent"));
        // a hypervisor it does not know, and an arm64 machine whose DMI says nothing: unknown, never none
        const auto other = tree({{"sys/class/dmi/id/sys_vendor", "innotek GmbH\n"}, {"proc/cpuinfo", "flags : fpu hypervisor\n"}});
        UPDRAFT_COMPARE(GuestProbe::fromRoot(other->path()).hypervisor, std::string("unknown"));
        UPDRAFT_COMPARE(GuestProbe::fromRoot(other->path()).guestTools, std::string("unknown"));
        const auto arm = tree({{"proc/cpuinfo", "processor : 0\nFeatures : fp asimd\n"}});
        UPDRAFT_COMPARE(GuestProbe::fromRoot(arm->path()).hypervisor, std::string("unknown"));
        UPDRAFT_COMPARE(GuestProbe::fromDmi("Apple Inc.", "Apple Virtualization Generic Platform"), std::string("apple"));
        UPDRAFT_COMPARE(GuestProbe::fromDmi("Apple Inc.", "Mac14,2"), std::string());
        UPDRAFT_COMPARE(GuestProbe::fromMacModel(false, "Mac14,2"), std::string("none"));
        UPDRAFT_COMPARE(GuestProbe::fromMacModel(true, "VMware20,1"), std::string("vmware"));
        UPDRAFT_COMPARE(GuestProbe::fromMacModel(true, "VirtualMac2,1"), std::string("apple"));
        UPDRAFT_COMPARE(GuestProbe::toolsFrom("qemu", {"qemu-ga"}, false), std::string("unknown"));   // /proc not readable
        UPDRAFT_COMPARE(GuestProbe::windowsService("vmware"), std::string("VMTools"));
        UPDRAFT_COMPARE(GuestProbe::windowsService("qemu"), std::string("QEMU-GA"));
        UPDRAFT_COMPARE(GuestProbe::windowsService("apple"), std::string());   // no service known: the fact stays unknown
        // this machine reports both facts, whatever they are
        const auto here = GuestProbe::probe();
        REQUIRE(!here.hypervisor.empty());
        REQUIRE(!here.guestTools.empty());
    }


    // Qt's /etc readers, quirks included: only double quotes are taken off, and a last line with no newline loses
    // its final character.
    void linuxReleaseFiles()
    {
        const auto with = [](std::map<std::string, std::string> files) {
            return [files](const std::string &p) { const auto it = files.find(p); return it == files.end() ? std::string() : it->second; };
        };
        UPDRAFT_COMPARE(OsVersion::linuxPrettyName(with({{"/etc/os-release", "ID=ubuntu\nPRETTY_NAME=\"Ubuntu 24.04.1 LTS\"\nVERSION_ID=\"24.04\"\n"}}), "Linux 6.8"), std::string("Ubuntu 24.04.1 LTS"));
        UPDRAFT_COMPARE(OsVersion::linuxPrettyName(with({{"/usr/lib/os-release", "PRETTY_NAME='Arch Linux'\n"}}), "Linux 6.8"), std::string("'Arch Linux'"));
        UPDRAFT_COMPARE(OsVersion::linuxPrettyName(with({{"/etc/os-release", "PRETTY_NAME=\"Fedora 41\""}}), "Linux 6.8"), std::string("\"Fedora 41"));
        UPDRAFT_COMPARE(OsVersion::linuxPrettyName(with({{"/etc/os-release", "ID=x\n"}}), "Linux 6.8"), std::string("Linux 6.8"));
        UPDRAFT_COMPARE(OsVersion::linuxPrettyName(with({{"/etc/lsb-release", "DISTRIB_ID=Foo\nDISTRIB_RELEASE=2\nDISTRIB_DESCRIPTION=Foo\n"},
                                                  {"/etc/foo-release", "  Foo Linux 2 (Bar)\n"}}), "Linux 6.8"), std::string("Foo Linux 2 (Bar)"));
        UPDRAFT_COMPARE(OsVersion::linuxPrettyName(with({{"/etc/redhat-release", "Red Hat Enterprise Linux release 9.4 (Plow)\nmore\n"}}), "Linux 6.8"), std::string("Red Hat Enterprise Linux release 9.4 (Plow)"));
        UPDRAFT_COMPARE(OsVersion::linuxPrettyName(with({{"/etc/debian_version", "12.5\n"}}), "Linux 6.8"), std::string("Linux 6.8"));
    }

    void utf16Slices()
    {
        UPDRAFT_COMPARE(Text::leftUtf16("ab😀cd", 3), std::string("ab"));
        UPDRAFT_COMPARE(Text::leftUtf16("ab😀cd", 4), std::string("ab😀"));
        UPDRAFT_COMPARE(Text::rightUtf16("ab😀cd", 3), std::string("cd"));
        UPDRAFT_COMPARE(Text::rightUtf16("ab😀cd", 4), std::string("😀cd"));
        UPDRAFT_COMPARE(Text::leftUtf16("é", 10), std::string("é"));
    }


    void commandsUseTheTargetsOperations()
    {
        FakeTarget t;
        fleet::Command c;
        c.action = fleet::CommandAction::Install;
        c.product = "other";
        c.version = "2.0.0";
        UPDRAFT_COMPARE(CommandExecutor(t).run(c).code, std::string("no-product"));
        c.product = "app";
        t.deferral = "outside the maintenance window";
        UPDRAFT_COMPARE(CommandExecutor(t).run(c).code, std::string("held"));
        c.overrideWindow = true;
        c.acceptLicense = "EULA";
        UPDRAFT_COMPARE(CommandExecutor(t).run(c).outcome, std::string("applied"));
        t.ok = false;
        c.action = fleet::CommandAction::Rollback;
        const auto r = CommandExecutor(t).run(c);
        UPDRAFT_COMPARE(r.outcome + " " + r.code, std::string("failed rollback"));
        c.action = fleet::CommandAction::Pause;
        CommandExecutor(t).run(c);
        UPDRAFT_COMPARE(t.calls, (std::vector<std::string>{"licence app EULA", "install app 2.0.0", "rollback app 2.0.0", "pause"}));
    }
};

UPDRAFT_CASE(TstTelemetry, linuxReleaseFiles)
UPDRAFT_CASE(TstTelemetry, guestFactsFromAFakeRoot)
UPDRAFT_CASE(TstTelemetry, utf16Slices)
UPDRAFT_CASE(TstTelemetry, commandsUseTheTargetsOperations)
