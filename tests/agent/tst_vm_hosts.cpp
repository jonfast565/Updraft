// libvirt and Hyper-V: what their tools are told, how their answers are read, and whose files are removed. A stand-in
// plays the tools; with UPDRAFT_LIBVIRT_TESTS=1 one case makes, runs and deletes a real VM in this user's libvirt session.
#include "updraft/agent/HyperVHost.h"
#include "updraft/agent/LibvirtHost.h"
#include "updraft/agent/VmFolder.h"
#include "updraft/agent/VmRunner.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Text.h"

#include "Files.h"
#include "Test.h"
#include "TestLoop.h"

#include <thread>
#include <cstdlib>
#include <filesystem>
#include <map>
#include <string>
#include <vector>

using namespace updraft;
using namespace updraft::agent;
using base::Text;

namespace {

base::Process::Outcome answer(std::string out, int code = 0, std::string err = {})
{
    base::Process::Outcome o;
    o.started = true;
    o.exitCode = code;
    o.output = std::move(out);
    o.errorOutput = std::move(err);
    return o;
}

VmCreate request(const std::string &dir, const std::string &hypervisor)
{
    VmCreate c;
    c.entry.name = "lab01";
    c.entry.hypervisor = hypervisor;
    c.entry.mac = "52:54:00:12:34:56";
    c.entry.network = "lab";
    c.entry.spec = fleet::VmSpec{};
    c.dir = dir;
    c.network.libvirt = "bridge:virbr0";
    c.network.hyperv = "Lab Switch";
    return c;
}

// virsh and qemu-img: keeps what was defined and answers from it.
struct Libvirt {
    std::vector<std::string> calls;
    std::string defined, state = "shut off", saved = "no", failing, others = "other\n";
    std::map<std::string, std::string> templates;
    bool kvm = true, uefi = false, old = false;
    std::string snapshots, info = R"({"actual-size":1000})", image = "\x89PNG\r\n\x1a\nrest";
    LibvirtHost host{"/usr/bin/virsh", "/usr/bin/qemu-img", [this](const std::string &program, const std::vector<std::string> &a) { return run(program, a); }};

    base::Process::Outcome run(const std::string &program, std::vector<std::string> a)
    {
        const bool virsh = program == "/usr/bin/virsh";
        if (virsh) {
            REQUIRE((a.size() > 3 && a[0] == "-q" && a[1] == "-c" && a[2] == "qemu:///session"));
            a.erase(a.begin(), a.begin() + 3);
        }
        calls.push_back((virsh ? "" : "qemu-img ") + Text::join(a, " "));
        if (!failing.empty() && a[0] == failing) return answer({}, 1, "error: it broke\n");
        if (a[0] == "list") return answer(others);
        if (a[0] == "domcapabilities") return answer("<x/>", kvm ? 0 : 1);
        if (a[0] == "define") {
            defined = base::Fs::readFile(a[1], 1 << 20).value_or("");
            // libvirt picks the firmware, and an old one drops a format it does not know
            if (uefi && !Text::contains(defined, "<nvram")) defined = Text::replaceAll(defined, "</os>", "<nvram template=\"/fw/VARS.fd\" format=\"raw\">/vars/lab01.fd</nvram></os>");
            if (uefi && old) defined = Text::replaceAll(defined, "format=\"qcow2\"", "format=\"raw\"");
        }
        if (a[0] == "dumpxml") return answer(templates.contains(a.back()) ? templates[a.back()] : defined);
        if (a[0] == "domstate") return answer(state + "\n\n");
        if (a[0] == "dominfo") return answer("Id:             -\nState:          shut off\nManaged save:   " + saved + "\nSecurity DOI:   0\n");
        if (a[0] == "snapshot-list") return answer(snapshots);
        if (a[0] == "info") return answer(info);
        if (a[0] == "screenshot") REQUIRE(base::Fs::writeFileAtomic(a.back(), image));
        if (!virsh) REQUIRE(base::Fs::writeFileAtomic(a[0] == "convert" ? a.back() : a[4], "disk"));
        return answer({});
    }
    bool called(const std::string &start) const
    {
        return std::any_of(calls.begin(), calls.end(), [&](const std::string &c) { return c.starts_with(start); });
    }
};

struct HyperV {
    std::string script, out;
    HyperVHost::Values values;
    int code = 0;
    HyperVHost host{[this](const std::string &s, const HyperVHost::Values &v) {
        script = s;
        values = v;
        return answer(out, code, code ? "New-VM : no switch\n" : "");
    }};
    std::string value(const std::string &name) const
    {
        for (const auto &[k, v] : values) if (k == name) return v;
        return "(none)";
    }
};

} // namespace

class TstVmHosts {
public:
    void aFolderGoesOnlyWithItsMark()
    {
        test::TempDir dir;
        const std::string folder = VmFolder::path(dir.path(), "lab01");
        REQUIRE(base::Fs::makeDirs(folder));
        REQUIRE(!VmFolder::remove(folder, "id-1").empty());
        REQUIRE(VmFolder::mark(folder, "id-1"));
        REQUIRE(!VmFolder::remove(folder, "id-2").empty());
        REQUIRE(!VmFolder::remove(folder, "").empty());
        REQUIRE(!VmFolder::remove("", "id-1").empty());
        REQUIRE(base::Fs::existsAny(folder));
        UPDRAFT_COMPARE(VmFolder::remove(folder, "id-1"), std::string());
        REQUIRE(!base::Fs::existsAny(folder));
    }

    void libvirtMakesAndDeletes()
    {
        test::TempDir dir;
        Libvirt v;
        VmCreate c = request(dir.path(), "libvirt");
        c.bootDisk = dir.path() + "/b.img";
        REQUIRE(base::Fs::writeFileAtomic(c.bootDisk, "fat"));
        const VmCreated made = v.host.create(c);
        REQUIRE_MESSAGE(made.code.empty(), made.error);
        UPDRAFT_COMPARE(made.id.size(), std::size_t(36));
        UPDRAFT_COMPARE(made.mac, c.entry.mac);
        const std::string folder = VmFolder::path(dir.path(), "lab01");
        REQUIRE(v.called("qemu-img create -q -f qcow2 " + folder + "/disk.qcow2 20G"));
        for (const char *part : {"<domain type=\"kvm\">", "<name>lab01</name>", "<memory unit=\"MiB\">2048</memory>", "<vcpu>2</vcpu>", "<os firmware=\"efi\">",
                                 "arch=\"aarch64\" machine=\"virt\"", "<source bridge=\"virbr0\" />", "enabled=\"no\" name=\"secure-boot\"", "/boot.qcow2\" />", "org.qemu.guest_agent.0"})
            REQUIRE_MESSAGE(Text::contains(v.defined, part), part);
        REQUIRE((Text::contains(v.defined, "vnc") && Text::contains(v.defined, "<listen type=\"socket\" />")));   // for pictures; no port
        // a name in use, and a folder that is there, are left alone
        UPDRAFT_COMPARE(v.host.create(c).code, std::string("exists"));
        VmCreate taken = c;
        taken.entry.name = "other";
        UPDRAFT_COMPARE(v.host.create(taken).code, std::string("exists"));

        v.state = "running";
        v.calls.clear();
        UPDRAFT_COMPARE(v.host.remove(made.id), std::string());
        REQUIRE(v.called("destroy " + made.id));
        REQUIRE(v.called("undefine " + made.id + " --managed-save --snapshots-metadata --nvram"));
        REQUIRE(!base::Fs::existsAny(folder));
    }

    void libvirtFailuresLeaveNothing()
    {
        test::TempDir dir;
        const VmCreate c = request(dir.path(), "libvirt");
        for (const char *what : {"list", "create", "define"}) {
            Libvirt v;
            v.failing = what;
            const VmCreated made = v.host.create(c);
            UPDRAFT_COMPARE(made.code, std::string("tool"));
            REQUIRE_MESSAGE(Text::contains(made.error, "it broke"), made.error);
            REQUIRE(made.id.empty());
            REQUIRE(!base::Fs::existsAny(VmFolder::path(dir.path(), "lab01")));
        }
        Libvirt v;
        const VmCreated made = v.host.create(c);
        v.failing = "undefine";
        REQUIRE(Text::contains(v.host.remove(made.id), "it broke"));
        REQUIRE(base::Fs::existsAny(VmFolder::path(dir.path(), "lab01")));   // still its VM
        for (const auto &[failing, state] : std::map<std::string, std::string>{{"destroy", "running"}, {"domstate", "running"}, {"", "something new"}}) {
            v.failing = failing;
            v.state = state;
            v.calls.clear();
            REQUIRE(!v.host.remove(made.id).empty());
            REQUIRE(!v.called("undefine"));
            REQUIRE(base::Fs::existsAny(VmFolder::path(dir.path(), "lab01")));
        }
        v.state = "shut off";
        // someone moved the disk elsewhere: that folder is not the agent's
        v.failing.clear();
        v.defined = Text::replaceAll(v.defined, VmFolder::path(dir.path(), "lab01"), dir.path());
        REQUIRE(Text::contains(v.host.remove(made.id), "its files stay"));
        REQUIRE(base::Fs::existsAny(dir.path()));
    }

    void libvirtStatesAndWords()
    {
        Libvirt v;
        const std::vector<std::tuple<std::string, std::string, VmPower>> all{
            {"running", "no", VmPower::Running}, {"paused", "no", VmPower::Running}, {"shut off", "no", VmPower::Stopped}, {"shut off", "yes", VmPower::Suspended},
            {"shut off", "unknown", VmPower::Unknown}, {"laufend", "no", VmPower::Unknown}, {"", "no", VmPower::Unknown}};
        for (const auto &[state, saved, power] : all) {
            v.state = state;
            v.saved = saved;
            REQUIRE_MESSAGE((v.host.power("u") == power), (state + "/" + saved));
        }
        v.calls.clear();
        REQUIRE((v.host.start("u").empty() && v.host.stop("u").empty() && v.host.suspend("u").empty() && v.host.resume("u").empty()));
        UPDRAFT_COMPARE(v.calls, (std::vector<std::string>{"start u", "destroy u", "managedsave u", "start u"}));
        for (const char *good : {"user", "bridge:br0", "bridge:virbr0"}) REQUIRE_MESSAGE(LibvirtHost::validNetwork(good), good);
        for (const char *bad : {"", "bridge:", "bridge:a b", "bridge:-x", "bridge:abcdefghijklmnop", "network:default"}) REQUIRE_MESSAGE(!LibvirtHost::validNetwork(bad), bad);
        REQUIRE(LibvirtHost::newUuid() != LibvirtHost::newUuid());
        UPDRAFT_COMPARE(LibvirtHost::newUuid()[14], '4');
    }

    void libvirtDescribesOtherMachines()
    {
        VmCreate c = request("/d", "libvirt");
        c.entry.spec->arch = "amd64";
        c.entry.spec->guest = "windows";
        c.network.libvirt = "user";
        const std::string windows = LibvirtXml::domain(c, {"u", "/d/<&\"'.qcow2", {}, false});
        for (const char *part : {"<domain type=\"qemu\">", "machine=\"q35\"", "bus=\"sata\"", "e1000e", "<listen type=\"socket\" />", "<interface type=\"user\">", "/d/&lt;&amp;&quot;"})
            REQUIRE_MESSAGE(Text::contains(windows, part), windows);
        UPDRAFT_COMPARE(LibvirtXml::disk(windows, nullptr), std::string("/d/<&\"'.qcow2"));
        // XML that is no domain says nothing
        for (const char *bad : {"", "<", "<domain/>", "<a><b></a>", "error: x"}) {
            std::string why;
            UPDRAFT_COMPARE(LibvirtXml::mac(bad), std::string());
            UPDRAFT_COMPARE(LibvirtXml::disk(bad, &why), std::string());
            REQUIRE(!why.empty());
        }
    }

    void libvirtCopiesATemplate()
    {
        test::TempDir dir;
        Libvirt v;
        VmCreate c = request(dir.path(), "libvirt");
        c.entry.spec.reset();
        c.templateRef = "base";
        v.templates["base"] = "<domain type='kvm'><name>base</name><uuid>1111</uuid><title>Mine</title><memory unit='KiB'>4194304</memory>"
                              "<os firmware='efi'><type arch='x86_64' machine='q35'>hvm</type><nvram>/home/me/base_VARS.fd</nvram><boot dev='hd'/><boot dev='cdrom'/></os><devices>"
                              "<disk type='file' device='disk'><source file='/home/me/base.qcow2'/><target dev='sda' bus='sata'/><boot order='1'/></disk>"
                              "<disk type='file' device='cdrom'><source file='/home/me/x.iso'/><target dev='sdb' bus='sata'/></disk>"
                              "<interface type='user'><mac address='52:54:00:AA:AA:AA'/></interface><interface type='user'><mac address='52:54:00:BB:BB:BB'/></interface>"
                              "<channel type='unix'><source mode='bind' path='/run/base.sock'/><target type='virtio' name='org.qemu.guest_agent.0'/></channel></devices></domain>";
        const VmCreated made = v.host.create(c);
        REQUIRE_MESSAGE(made.code.empty(), made.error);
        UPDRAFT_COMPARE(made.mac, c.entry.mac);
        REQUIRE(v.called("qemu-img convert -O qcow2 /home/me/base.qcow2 " + VmFolder::path(dir.path(), "lab01") + "/disk.qcow2"));
        for (const char *gone : {"/home/me", "base", "1111", "Mine", "cdrom", "AA:AA", "BB:BB", "<boot dev"}) REQUIRE_MESSAGE(!Text::contains(v.defined, gone), gone);
        for (const char *kept : {"4194304", "bus=\"sata\"", "guest_agent"}) REQUIRE_MESSAGE(Text::contains(v.defined, kept), kept);

        c.entry.name = "lab02";
        v.state = "running";
        REQUIRE(Text::contains(v.host.create(c).error, "must be shut off"));
        v.state = "shut off";
        v.templates["base"] = Text::replaceAll(v.templates["base"], "cdrom'>", "disk'>");
        REQUIRE(Text::contains(v.host.create(c).error, "more than one hard disk"));
        REQUIRE(!base::Fs::existsAny(VmFolder::path(dir.path(), "lab02")));
    }

    void hyperVMakesAndDeletes()
    {
        test::TempDir dir;
        HyperV v;
        const VmCreate c = request(dir.path(), "hyperv");
        const std::string folder = VmFolder::path(dir.path(), "lab01");
        v.out = "id 6f1c\r\nmac 525400123456\r\n";
        const VmCreated made = v.host.create(c);
        REQUIRE_MESSAGE(made.code.empty(), made.error);
        UPDRAFT_COMPARE(made.id, std::string("6f1c"));
        UPDRAFT_COMPARE(made.mac, c.entry.mac);
        UPDRAFT_COMPARE(v.value("SWITCH"), std::string("Lab Switch"));
        UPDRAFT_COMPARE(v.value("GIB"), std::string("20"));
        UPDRAFT_COMPARE(v.value("TEMPLATE"), std::string());
        for (const char *value : {"lab01", "Lab Switch", "52:54"}) REQUIRE(!Text::contains(v.script, value));   // never script text
        UPDRAFT_COMPARE(v.host.create(c).code, std::string("exists"));
        v.out = "folder " + folder + "/lab01\r\n";
        UPDRAFT_COMPARE(v.host.remove("6f1c"), std::string());
        UPDRAFT_COMPARE(v.value("ID"), std::string("6f1c"));
        REQUIRE(!base::Fs::existsAny(folder));
        // a VM moved elsewhere keeps its files
        REQUIRE(base::Fs::makeDirs(folder));
        REQUIRE(Text::contains(v.host.remove("6f1c"), "its files stay"));
        REQUIRE(base::Fs::existsAny(folder));
    }

    void hyperVFailures()
    {
        test::TempDir dir;
        HyperV v;
        const VmCreate c = request(dir.path(), "hyperv");
        v.out = "exists\r\n";
        UPDRAFT_COMPARE(v.host.create(c).code, std::string("exists"));
        v.out.clear();
        UPDRAFT_COMPARE(v.host.create(c).code, std::string("tool"));
        v.code = 1;
        REQUIRE(Text::contains(v.host.create(c).error, "no switch"));
        REQUIRE(!base::Fs::existsAny(VmFolder::path(dir.path(), "lab01")));
        // half made: it is the agent's, so it can be deleted
        v.out = "id 6f1c\r\n";
        const VmCreated half = v.host.create(c);
        UPDRAFT_COMPARE(half.code, std::string("tool"));
        UPDRAFT_COMPARE(half.id, std::string("6f1c"));
        REQUIRE(VmFolder::owns(VmFolder::path(dir.path(), "lab01"), "6f1c"));
        REQUIRE(Text::contains(v.host.start("6f1c"), "Start-VM"));
        v.code = 0;
        for (const auto &[state, power] : std::map<std::string, VmPower>{{"Off", VmPower::Stopped}, {"Saved", VmPower::Suspended}, {"Running", VmPower::Running}, {"Paused", VmPower::Running}, {"Saving", VmPower::Unknown}}) {
            v.out = "state " + state + "\r\n";
            REQUIRE_MESSAGE((v.host.power("6f1c") == power), state);
        }
        for (const char *script : {HyperVHost::kCreate, HyperVHost::kStart, HyperVHost::kStop, HyperVHost::kSuspend, HyperVHost::kDelete, HyperVHost::kPower})
            REQUIRE(!Text::contains(script, "\""));
        REQUIRE((HyperVHost::validSwitch("Default Switch") && HyperVHost::validSwitch("Büro")));
        for (const char *bad : {"", "a*", "a?", "[a]", "a\nb"}) REQUIRE(!HyperVHost::validSwitch(bad));
    }

    // Windows' own PowerShell reads the scripts without an error, and a value arrives as it was sent, never run as code.
    void hyperVScriptsAreSound()
    {
#ifndef _WIN32
        UPDRAFT_SKIP("needs Windows PowerShell");
#endif
        const auto run = HyperVHost::powerShell(HyperVHost::defaultPowerShell());
        const std::string parse = "$e = $null\n$t = [System.Management.Automation.PSParser]::Tokenize($env:UPDRAFT_VM_SCRIPT, [ref]$e)\n'errors ' + $e.Count\n'tokens ' + ($t.Count -gt 5)";
        for (const char *script : {HyperVHost::kCreate, HyperVHost::kStart, HyperVHost::kStop, HyperVHost::kSuspend, HyperVHost::kDelete, HyperVHost::kPower}) {
            const auto o = run(parse, {{"SCRIPT", script}});
            REQUIRE_MESSAGE(o.ok(), o.errorOutput);
            REQUIRE_MESSAGE((Text::contains(o.output, "errors 0") && Text::contains(o.output, "tokens True")), o.output);
        }
        const std::string value = "a'; $(exit 3) \" & calc `x` %PATH%";
        UPDRAFT_COMPARE(Text::trimmed(run("$env:UPDRAFT_VM_V", {{"V", value}}).output), value);
        // without the Hyper-V module every op says why
        HyperVHost host(run);
        REQUIRE(!host.start("00000000-0000-0000-0000-000000000000").empty());
        REQUIRE((host.power("00000000-0000-0000-0000-000000000000") == VmPower::Unknown));
    }

    // The owner's gate for the new ones: their network must exist there, and Hyper-V runs the host's architecture only.
    void theRunnerKnowsThem()
    {
        AgentConfig::Vms config;
        config.enabled = true;
        config.hypervisors = {"libvirt", "hyperv"};
        config.networks["lab"].libvirt = "user";
        config.networks["both"].libvirt = "user";
        config.networks["both"].hyperv = "Lab Switch";
        VmRunner::Options o;
        o.config = config;
        VmRunner runner(test::TestLoop::loop(), o, {}, R"([{"name":"lab09","hypervisor":"libvirt","id":"u"},{"name":"lab08","hypervisor":"hyperv","id":"g"},{"name":"lab07","hypervisor":"xen","id":"x"}])");
        UPDRAFT_COMPARE(runner.owned().size(), std::size_t(2));
        fleet::VmEntry e = request("/d", "libvirt").entry;
        e.boot = "disk";
        UPDRAFT_COMPARE(runner.refusal({{e}}), std::string());
        e.hypervisor = "hyperv";
        UPDRAFT_COMPARE(runner.refusal({{e}}), std::string("network"));
        e.network = "both";
        e.spec->arch = VmRunner::nativeArch();
        UPDRAFT_COMPARE(runner.refusal({{e}}), std::string());
        e.spec->arch = e.spec->arch == "arm64" ? "amd64" : "arm64";
        UPDRAFT_COMPARE(runner.refusal({{e}}), std::string("arch"));
        fleet::VmEntry shot;
        shot.op = fleet::VmEntry::Op::Snapshot;
        shot.name = "lab09";
        UPDRAFT_COMPARE(runner.refusal({{shot}}), std::string());
        o.config.maxSnapshots = 0;
        VmRunner none(test::TestLoop::loop(), o, {}, R"([{"name":"lab09","hypervisor":"libvirt","id":"u"},{"name":"lab08","hypervisor":"hyperv","id":"g"}])");
        UPDRAFT_COMPARE(none.refusal({{shot}}), std::string("snapshots-off"));
        shot.name = "lab08";
        shot.snapshot = "s";
        UPDRAFT_COMPARE(runner.refusal({{shot}}), std::string("snapshots-unsupported"));
    }

    void libvirtSnapshotsKeepTheBootVariables()
    {
        test::TempDir dir;
        Libvirt v;
        v.uefi = true;
        const VmCreated made = v.host.create(request(dir.path(), "libvirt"));
        REQUIRE_MESSAGE(made.code.empty(), made.error);
        const std::string vars = VmFolder::file(VmFolder::path(dir.path(), "lab01"), "nvram.qcow2");
        REQUIRE(v.called("qemu-img convert -f raw -O qcow2 /fw/VARS.fd " + vars));
        REQUIRE(Text::contains(v.defined, "format=\"qcow2\">" + vars + "</nvram>"));
        UPDRAFT_COMPARE(v.host.snapshotsUnsupported(), std::string());
        UPDRAFT_COMPARE(v.host.takeSnapshot(made.id, "before"), std::string());
        REQUIRE(v.called("snapshot-create-as " + made.id + " --name before --atomic"));
        v.snapshots = "before\nby hand\n\n";
        const auto names = v.host.snapshots(made.id, nullptr);
        REQUIRE(names);
        UPDRAFT_COMPARE(*names, (std::vector<std::string>{"before", "by hand"}));
        v.info = R"({"actual-size":5000,"snapshots":[{"name":"before","vm-state-size":700},{"name":"by hand","vm-state-size":0}]})";
        const auto space = v.host.space(made.id);
        REQUIRE((space && space->states && space->freeBytes > 0));
        UPDRAFT_COMPARE(space->states->at("before"), std::int64_t(700));
        UPDRAFT_COMPARE(space->memoryBytes, std::int64_t(2048) << 20);
        UPDRAFT_COMPARE(space->total(), std::int64_t(10000));   // the disk and the variables
        v.info = "not json";
        REQUIRE(!v.host.space(made.id));

        v.saved = "yes";   // suspended: its memory would be missing from a snapshot, and must not start on older disks
        REQUIRE(Text::contains(v.host.takeSnapshot(made.id, "later"), "suspended"));
        v.calls.clear();
        UPDRAFT_COMPARE(v.host.revertTo(made.id, "before"), std::string());
        REQUIRE(v.called("managedsave-remove " + made.id));
        REQUIRE(v.called("snapshot-revert " + made.id + " before"));
        v.failing = "managedsave-remove";
        v.calls.clear();
        REQUIRE(!v.host.revertTo(made.id, "before").empty());
        REQUIRE(!v.called("snapshot-revert"));
        v.failing = "snapshot-list";
        std::string why;
        REQUIRE((!v.host.snapshots(made.id, &why) && !why.empty()));
    }

    // One that cannot keep the variables in qcow2 still gets its VM, and says why it takes no snapshot.
    void anOldLibvirtMakesVmsWithoutSnapshots()
    {
        test::TempDir dir;
        Libvirt v;
        v.uefi = v.old = true;
        const VmCreated made = v.host.create(request(dir.path(), "libvirt"));
        REQUIRE_MESSAGE(made.code.empty(), made.error);
        REQUIRE(Text::contains(v.defined, "/vars/lab01.fd</nvram>"));
        REQUIRE(!base::Fs::existsAny(VmFolder::file(VmFolder::path(dir.path(), "lab01"), "nvram.qcow2")));
        REQUIRE(Text::contains(v.host.takeSnapshot(made.id, "before"), "not qcow2"));
        REQUIRE(!v.called("snapshot-create-as"));
    }

    void picturesAreForTheOwnersOwnVms()
    {
        Libvirt v;
        v.state = "running";
        VmRunner::Options o;
        o.config.enabled = true;
        o.config.hypervisors = {"libvirt"};
        o.hosts["libvirt"] = std::shared_ptr<VmHost>(&v.host, [](VmHost *) {});
        o.hosts["utm"] = std::make_shared<UtmHost>([](const std::string &, const std::vector<std::string> &) { return answer({}); });
        const std::string registry = R"([{"name":"lab01","hypervisor":"libvirt","id":"u-1"},{"name":"mac01","hypervisor":"utm","id":"u-2"}])";
        VmRunner::Picture job;
        UPDRAFT_COMPARE(VmRunner(test::TestLoop::loop(), o, {}, registry).picture("lab01", &job), std::string("pictures-off"));
        o.config.pictures = true;
        VmRunner runner(test::TestLoop::loop(), o, {}, registry);
        UPDRAFT_COMPARE(runner.picture("other", &job), std::string("not-ours"));
        UPDRAFT_COMPARE(runner.picture("mac01", &job), std::string("hypervisor-off"));
        UPDRAFT_COMPARE(runner.picture("lab01", &job), std::string());
        std::string image;
        UPDRAFT_COMPARE(job(&image), std::string());
        UPDRAFT_COMPARE(image, v.image);
        const std::string call = v.calls.back(), file = call.substr(call.find("--file ") + 7);
        REQUIRE(!base::Fs::existsAny(base::Fs::utf8(base::Fs::path(file).parent_path())));   // nothing stays
        v.image = "<html>";
        REQUIRE(Text::contains(job(&image), "no picture"));
        v.state = "shut off";
        UPDRAFT_COMPARE(job(&image), std::string("it is not running"));
        o.config.hypervisors.push_back("utm");
        UPDRAFT_COMPARE(VmRunner(test::TestLoop::loop(), o, {}, registry).picture("mac01", &job), std::string("pictures-unsupported"));
    }

    // An empty VM of its own: it stops in the firmware, which is enough of a screen and of memory to save.
    void aRealFusion()
    {
        const char *on = std::getenv("UPDRAFT_FUSION_TESTS");
        if (!on || std::string(on) != "1") {
            MESSAGE("skipped: set UPDRAFT_FUSION_TESTS=1 on a Mac with VMware Fusion");
            return;
        }
        test::TempDir dir;
        const std::string tools = "/Applications/VMware Fusion.app/Contents/Library/";
        FusionHost host(tools + "vmcli", tools + "vmrun", VmHost::processExec(120000, {}, true));
        VmCreate c = request(dir.path(), "fusion");
        c.entry.name = "updraft-test-" + LibvirtHost::newUuid().substr(0, 8);
        c.entry.mac = "00:50:56:00:12:34";
        c.entry.spec->arch = VmRunner::nativeArch();
        c.entry.spec->memoryMib = 512;
        c.entry.spec->diskGib = 4;
        c.network.fusion = "hostonly";
        const VmCreated made = host.create(c);
        REQUIRE_MESSAGE(made.code.empty(), made.error);
        struct Gone {
            FusionHost &host;
            std::string id;
            ~Gone() { if (host.power(id) == VmPower::Running) (void)host.stop(id); (void)host.remove(id); }
        } gone{host, made.id};
        UPDRAFT_COMPARE(host.takeSnapshot(made.id, "off"), std::string());
        UPDRAFT_COMPARE(host.start(made.id), std::string());
        REQUIRE((host.power(made.id) == VmPower::Running));
        std::this_thread::sleep_for(std::chrono::seconds(5));
        const std::string picture = dir.path() + "/screen.png";
        UPDRAFT_COMPARE(host.picture(made.id, picture), std::string());
        UPDRAFT_COMPARE(VmRunner::pictureType(base::Fs::readFile(picture, VmRunner::kMaxPicture).value_or("")), std::string("png"));
        const auto before = host.space(made.id);
        UPDRAFT_COMPARE(host.takeSnapshot(made.id, "on"), std::string());
        const auto after = host.space(made.id);
        REQUIRE((before && after && after->total() > before->total()));
        UPDRAFT_COMPARE(host.snapshots(made.id, nullptr).value_or(std::vector<std::string>{}), (std::vector<std::string>{"off", "on"}));
        const std::string memory = c.entry.name + "-Snapshot2.vmem";
        REQUIRE(std::any_of(after->files.begin(), after->files.end(), [&](const auto &f) { return base::Fs::utf8(base::Fs::path(f.first).filename()) == memory && f.second > 0; }));
        UPDRAFT_COMPARE(host.stop(made.id), std::string());
        UPDRAFT_COMPARE(host.revertTo(made.id, "on"), std::string());
        REQUIRE((host.power(made.id) == VmPower::Suspended));   // with its memory
        UPDRAFT_COMPARE(host.revertTo(made.id, "off"), std::string());
        REQUIRE((host.power(made.id) == VmPower::Stopped));
        UPDRAFT_COMPARE(host.deleteSnapshot(made.id, "on"), std::string());
        UPDRAFT_COMPARE(host.snapshots(made.id, nullptr).value_or(std::vector<std::string>{}), std::vector<std::string>{"off"});
    }

    void aRealLibvirtSession()
    {
        const char *on = std::getenv("UPDRAFT_LIBVIRT_TESTS");
        if (!on || std::string(on) != "1") {
            MESSAGE("skipped: set UPDRAFT_LIBVIRT_TESTS=1 where libvirt's user session works");
            return;
        }
        test::TempDir dir;
        LibvirtHost host("/usr/bin/virsh", "/usr/bin/qemu-img", VmHost::processExec(120000, {}, true));
        VmCreate c = request(dir.path(), "libvirt");
        c.entry.name = "updraft-test-" + LibvirtHost::newUuid().substr(0, 8);
        c.entry.spec->arch = VmRunner::nativeArch();
        c.entry.spec->memoryMib = 512;
        c.entry.spec->diskGib = 4;
        c.network.libvirt = "user";
        c.bootDisk = dir.path() + "/b.img";
        REQUIRE(base::Fs::writeFileAtomic(c.bootDisk, std::string(1 << 20, '\0')));
        const VmCreated made = host.create(c);
        REQUIRE_MESSAGE(made.code.empty(), made.error);
        UPDRAFT_COMPARE(made.mac, c.entry.mac);
        REQUIRE((host.power(made.id) == VmPower::Stopped));
        UPDRAFT_COMPARE(host.takeSnapshot(made.id, "off"), std::string());
        UPDRAFT_COMPARE(host.start(made.id), std::string());
        REQUIRE((host.power(made.id) == VmPower::Running));
        const auto before = host.space(made.id);
        UPDRAFT_COMPARE(host.takeSnapshot(made.id, "on"), std::string());
        const auto after = host.space(made.id);
        REQUIRE((before && after && after->states));
        REQUIRE((after->states->at("off") == 0 && after->states->at("on") > 0 && after->total() > before->total()));
        UPDRAFT_COMPARE(host.revertTo(made.id, "on"), std::string());
        REQUIRE((host.power(made.id) == VmPower::Running));
        const std::string picture = dir.path() + "/screen";
        UPDRAFT_COMPARE(host.picture(made.id, picture), std::string());
        REQUIRE(!VmRunner::pictureType(base::Fs::readFile(picture, VmRunner::kMaxPicture).value_or("")).empty());
        UPDRAFT_COMPARE(host.suspend(made.id), std::string());
        UPDRAFT_COMPARE(host.revertTo(made.id, "off"), std::string());   // the saved memory goes with it
        REQUIRE((host.power(made.id) == VmPower::Stopped));
        UPDRAFT_COMPARE(host.deleteSnapshot(made.id, "off"), std::string());
        UPDRAFT_COMPARE(host.snapshots(made.id, nullptr).value_or(std::vector<std::string>{}), std::vector<std::string>{"on"});
        UPDRAFT_COMPARE(host.start(made.id), std::string());
        UPDRAFT_COMPARE(host.suspend(made.id), std::string());
        REQUIRE((host.power(made.id) == VmPower::Suspended));
        UPDRAFT_COMPARE(host.resume(made.id), std::string());
        UPDRAFT_COMPARE(host.stop(made.id), std::string());
        REQUIRE((host.power(made.id) == VmPower::Stopped));

        VmCreate copy = c;   // from the one just made, once its boot disk is gone from the description
        copy.entry.name += "-copy";
        copy.entry.mac = "52:54:00:12:34:57";
        copy.entry.spec.reset();
        copy.templateRef = made.id;
        REQUIRE(Text::contains(host.create(copy).error, "more than one hard disk"));
        c.bootDisk.clear();
        UPDRAFT_COMPARE(host.remove(made.id), std::string());
        REQUIRE(!base::Fs::existsAny(VmFolder::path(dir.path(), c.entry.name)));
        const VmCreated plain = host.create(c);
        REQUIRE_MESSAGE(plain.code.empty(), plain.error);
        copy.templateRef = plain.id;
        copy.bootDisk.clear();
        const VmCreated copied = host.create(copy);
        REQUIRE_MESSAGE(copied.code.empty(), copied.error);
        UPDRAFT_COMPARE(copied.mac, copy.entry.mac);
        UPDRAFT_COMPARE(host.start(copied.id), std::string());
        UPDRAFT_COMPARE(host.remove(copied.id), std::string());
        UPDRAFT_COMPARE(host.remove(plain.id), std::string());
        REQUIRE((host.power(plain.id) == VmPower::Unknown));
    }
};

UPDRAFT_CASE(TstVmHosts, aFolderGoesOnlyWithItsMark)
UPDRAFT_CASE(TstVmHosts, libvirtMakesAndDeletes)
UPDRAFT_CASE(TstVmHosts, libvirtFailuresLeaveNothing)
UPDRAFT_CASE(TstVmHosts, libvirtStatesAndWords)
UPDRAFT_CASE(TstVmHosts, libvirtDescribesOtherMachines)
UPDRAFT_CASE(TstVmHosts, libvirtCopiesATemplate)
UPDRAFT_CASE(TstVmHosts, hyperVMakesAndDeletes)
UPDRAFT_CASE(TstVmHosts, hyperVFailures)
UPDRAFT_CASE(TstVmHosts, hyperVScriptsAreSound)
UPDRAFT_CASE(TstVmHosts, theRunnerKnowsThem)
UPDRAFT_CASE(TstVmHosts, libvirtSnapshotsKeepTheBootVariables)
UPDRAFT_CASE(TstVmHosts, anOldLibvirtMakesVmsWithoutSnapshots)
UPDRAFT_CASE(TstVmHosts, picturesAreForTheOwnersOwnVms)
UPDRAFT_CASE(TstVmHosts, aRealFusion)
UPDRAFT_CASE(TstVmHosts, aRealLibvirtSession)
