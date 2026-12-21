// Virtual machines: the signed vm payload, the owner's gate, the record of the agent's own VMs, and the exact
// arguments Fusion's and UTM's tools get. Nothing here runs a hypervisor: a fake host records what it is asked.
#include "updraft/agent/CommandExecutor.h"
#include "updraft/agent/VmHost.h"
#include "updraft/agent/VmRunner.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Json.h"
#include "updraft/base/Text.h"
#include "updraft/fleet/Command.h"

#include "Files.h"
#include "Test.h"
#include "TestLoop.h"

#include <map>
#include <memory>
#include <string>
#include <vector>

using namespace updraft;
using namespace updraft::agent;
using fleet::VmEntry;
using fleet::Vms;

namespace {

// Records every call; a VM gets the MAC it asked for unless `mac` says otherwise.
class FakeHost : public VmHost {
public:
    std::vector<std::string> calls;
    std::string mac, createCode, startError;
    std::vector<VmCreate> made;
    VmCreated create(const VmCreate &c) override
    {
        calls.push_back("create " + c.entry.name + (c.bootDisk.empty() ? "" : " +boot"));
        made.push_back(c);
        if (!createCode.empty()) return {{}, {}, createCode, "it broke"};
        return {"id-" + c.entry.name, mac.empty() ? c.entry.mac : mac, {}, {}};
    }
    std::string start(const std::string &id) override { calls.push_back("start " + id); return startError; }
    std::string stop(const std::string &id) override { calls.push_back("stop " + id); return {}; }
    std::string remove(const std::string &id) override { calls.push_back("delete " + id); return {}; }
};

AgentConfig::Vms gate()
{
    AgentConfig::Vms g;
    g.enabled = true;
    g.hypervisors = {"fusion", "utm"};
    g.templates = {{"debian-base", "/vms/base.vmwarevm/base.vmx"}};
    g.networks = {{"lab", {"vmnet1", "host"}}, {"fusion-only", {"nat", ""}}};
    g.maxVms = 3;
    return g;
}

VmEntry createEntry(const std::string &name, const std::string &hv = "fusion", const std::string &mac = "00:50:56:00:12:34")
{
    VmEntry e;
    e.name = name;
    e.hypervisor = hv;
    e.mac = mac;
    e.network = "lab";
    e.boot = "disk";
    e.spec = fleet::VmSpec{};
    return e;
}

VmEntry named(VmEntry::Op op, const std::string &name)
{
    VmEntry e;
    e.op = op;
    e.name = name;
    return e;
}

struct Rig {
    test::TempDir dir;
    std::shared_ptr<FakeHost> fusion = std::make_shared<FakeHost>(), utm = std::make_shared<FakeHost>();
    std::map<std::string, std::vector<std::string>> results;
    std::map<std::string, std::string> output;
    std::string registry, running = "none yet";
    std::unique_ptr<VmRunner> runner;
    explicit Rig(AgentConfig::Vms config = gate(), bool user = true, const std::string &saved = {})
    {
        VmRunner::Options o;
        o.config = std::move(config);
        o.config.dir = dir.path();
        o.userScope = user;
        o.hosts = {{"fusion", fusion}, {"utm", utm}};
        VmRunner::Host h;
        h.chunk = [this](const std::string &id, const ScriptChunk &c) { output[id] += c.data; };
        h.result = [this](const std::string &id, const std::string &outcome, const std::string &code, const std::string &detail) {
            results[id] = {outcome, code, detail};
        };
        h.save = [this](const std::string &r) { registry = r; };
        h.running = [this](const std::string &id) { running = id; };
        runner = std::make_unique<VmRunner>(test::TestLoop::loop(), std::move(o), std::move(h), saved);
    }
    std::vector<std::string> run(const std::string &id, std::vector<VmEntry> entries)
    {
        REQUIRE(runner->start(id, {std::move(entries)}));
        UPDRAFT_TRY(results.contains(id), 20000);
        return results[id];
    }
};

base::Process::Outcome ok(std::string out = {})
{
    base::Process::Outcome o;
    o.started = true;
    o.exitCode = 0;
    o.output = std::move(out);
    return o;
}

} // namespace

class TstVms {
public:
    // Everything that reaches a hypervisor's command line is checked: names, MACs (Fusion's own range), sizes, ops.
    void payloadsAreChecked()
    {
        const auto read = [](const std::string &json, std::string *why) {
            Vms v;
            const auto parsed = base::Json::parse(json);
            return parsed && Vms::read(*parsed, &v, why);
        };
        std::string why;
        REQUIRE_MESSAGE(read(R"([{"op":"create","name":"lab01","hypervisor":"fusion","spec":{"arch":"arm64","cpus":2,"memory_mib":2048,"disk_gib":20},)"
                             R"("mac":"00:50:56:00:12:34","network":"lab"},{"op":"stop","name":"lab02"}])", &why), why);
        const std::vector<std::pair<std::string, std::string>> bad = {
            {R"([])", "1 to 32"},
            {R"([{"op":"reboot","name":"a"}])", "op must be"},
            {R"([{"op":"stop","name":"Lab01"}])", ".name must be"},
            {R"([{"op":"stop","name":"../x"}])", ".name must be"},
            {R"([{"op":"stop","name":"a","mac":"00:50:56:00:00:01"}])", "only for create"},
            {R"([{"op":"create","name":"a","hypervisor":"virtualbox"}])", "hypervisor must be"},
            {R"([{"op":"create","name":"a","hypervisor":"fusion","mac":"00:50:56:00:00:01","network":"lab"}])", "either a template or a spec"},
            {R"([{"op":"create","name":"a","hypervisor":"fusion","spec":{},"template":"t","mac":"00:50:56:00:00:01","network":"lab"}])", "either a template or a spec"},
            {R"([{"op":"create","name":"a","hypervisor":"fusion","spec":{},"mac":"00:50:56:40:00:01","network":"lab"}])", "from 00:50:56:00:00:00"},
            {R"([{"op":"create","name":"a","hypervisor":"fusion","spec":{},"mac":"52:54:00:00:00:01","network":"lab"}])", "from 00:50:56:00:00:00"},
            {R"([{"op":"create","name":"a","hypervisor":"utm","spec":{},"mac":"01:54:00:00:00:01","network":"lab"}])", "unicast"},
            {R"([{"op":"create","name":"a","hypervisor":"utm","spec":{},"mac":"52:54:00:AA:00:01","network":"lab"}])", "lower-case"},
            {R"([{"op":"create","name":"a","hypervisor":"utm","spec":{"cpus":64},"mac":"52:54:00:00:00:01","network":"lab"}])", "cpus must be"},
            {R"([{"op":"create","name":"a","hypervisor":"utm","spec":{"memory_mib":100},"mac":"52:54:00:00:00:01","network":"lab"}])", "memory_mib"},
            {R"([{"op":"create","name":"a","hypervisor":"utm","spec":{"arch":"riscv"},"mac":"52:54:00:00:00:01","network":"lab"}])", "arch must be"},
            {R"([{"op":"create","name":"a","hypervisor":"utm","spec":{},"mac":"52:54:00:00:00:01","network":"Lab Net"}])", "network must name"},
            {R"([{"op":"create","name":"a","hypervisor":"utm","spec":{},"mac":"52:54:00:00:00:01","network":"lab","boot":"pxe"}])", "boot must be"},
            {R"([{"op":"stop","name":"a"},{"op":"start","name":"a"}])", "twice"},
            {R"([{"op":"create","name":"a","hypervisor":"utm","spec":{"guest":"windows","memory_mib":2048,"disk_gib":64},"mac":"52:54:00:00:00:01","network":"lab"}])",
             "windows needs"},
            {R"([{"op":"create","name":"a","hypervisor":"utm","spec":{"guest":"windows","memory_mib":4096,"disk_gib":32},"mac":"52:54:00:00:00:01","network":"lab"}])",
             "windows needs"},
            {R"([{"op":"create","name":"a","hypervisor":"utm","spec":{},"mac":"52:54:00:00:00:01","network":"lab"},)"
             R"({"op":"create","name":"b","hypervisor":"utm","spec":{},"mac":"52:54:00:00:00:01","network":"lab"}])", "two machines the MAC"},
        };
        for (const auto &[json, expect] : bad) {
            REQUIRE_MESSAGE(!read(json, &why), json);
            REQUIRE_MESSAGE(why.find(expect) != std::string::npos, why);
        }
        fleet::Command c;
        c.id = "cmd-vm";
        c.serial = 4;
        c.action = fleet::CommandAction::Vm;
        c.allMachines = true;
        c.expires = base::Time::now() + std::chrono::hours(1);
        c.vms.vms = {createEntry("lab01"), named(VmEntry::Op::Delete, "lab02")};
        const auto back = fleet::CommandCodec::decode(fleet::CommandCodec::encode(c), &why);
        REQUIRE_MESSAGE(back, why);
        UPDRAFT_COMPARE(fleet::CommandCodec::encode(*back), fleet::CommandCodec::encode(c));
        UPDRAFT_COMPARE(back->vms.vms[0].spec->memoryMib, 2048);
    }

    // The owner's gate: nothing it did not name, within its limits, and only on the VMs this agent made.
    void theOwnersGate()
    {
        AgentConfig::Vms off = gate();
        off.enabled = false;
        UPDRAFT_COMPARE(Rig(off).runner->refusal({{createEntry("a")}}), std::string("vms-off"));
        UPDRAFT_COMPARE(Rig(gate(), false).runner->refusal({{createEntry("a")}}), std::string("needs-user"));
        AgentConfig::Vms fusionOnly = gate();
        fusionOnly.hypervisors = {"fusion"};
        UPDRAFT_COMPARE(Rig(fusionOnly).runner->refusal({{createEntry("a", "utm", "52:54:00:00:00:01")}}), std::string("hypervisor-off"));
        Rig rig;
        auto e = createEntry("a");
        e.spec.reset();
        e.templateName = "ubuntu-base";
        UPDRAFT_COMPARE(rig.runner->refusal({{e}}), std::string("template"));
        e.templateName = "debian-base";
        UPDRAFT_COMPARE(rig.runner->refusal({{e}}), std::string());
        e = createEntry("a", "utm", "52:54:00:00:00:01");
        e.network = "fusion-only";   // no UTM network under that name
        UPDRAFT_COMPARE(rig.runner->refusal({{e}}), std::string("network"));
        e.network = "nowhere";
        UPDRAFT_COMPARE(rig.runner->refusal({{e}}), std::string("network"));
        e = createEntry("a");
        e.spec->memoryMib = 16384;
        UPDRAFT_COMPARE(rig.runner->refusal({{e}}), std::string("limit"));
        UPDRAFT_COMPARE(rig.runner->refusal({{createEntry("a"), createEntry("b", "fusion", "00:50:56:00:00:02"), createEntry("c", "fusion", "00:50:56:00:00:03"),
                                              createEntry("d", "fusion", "00:50:56:00:00:04")}}), std::string("limit"));
        e = createEntry("a");
        e.boot = "ipxe-disk";   // no boot server here
        UPDRAFT_COMPARE(rig.runner->refusal({{e}}), std::string("boot"));
        UPDRAFT_COMPARE(rig.runner->refusal({{named(VmEntry::Op::Delete, "someone-elses")}}), std::string("not-ours"));
    }

    // Created, started, recorded (and saved at once); then stopped and deleted by the record's id, never by name.
    void createsStartsAndDeletesItsOwn()
    {
        Rig rig;
        auto r = rig.run("c1", {createEntry("lab01"), createEntry("lab02", "utm", "52:54:00:00:00:02")});
        UPDRAFT_COMPARE(r[0], std::string("applied"));
        UPDRAFT_COMPARE(rig.fusion->calls, (std::vector<std::string>{"create lab01", "start id-lab01"}));
        UPDRAFT_COMPARE(rig.utm->calls, (std::vector<std::string>{"create lab02", "start id-lab02"}));
        UPDRAFT_TRY(rig.runner->owned().size() == 2, 5000);
        REQUIRE(base::Text::contains(rig.registry, R"({"hypervisor":"fusion","id":"id-lab01","name":"lab01"})"));
        UPDRAFT_TRY(base::Text::contains(rig.output["c1"], "lab02: started\n"), 5000);
        REQUIRE(base::Text::contains(rig.output["c1"], "lab01: created on fusion (arm64, 2 CPUs, 2048 MiB, 20 GiB), 00:50:56:00:12:34 on lab\n"));
        UPDRAFT_COMPARE(rig.runner->refusal({{createEntry("lab01", "fusion", "00:50:56:00:00:09")}}), std::string("exists"));
        r = rig.run("c2", {named(VmEntry::Op::Stop, "lab01"), named(VmEntry::Op::Delete, "lab01")});
        UPDRAFT_COMPARE(r[0], std::string("applied"));
        UPDRAFT_COMPARE(rig.fusion->calls.back(), std::string("delete id-lab01"));
        UPDRAFT_TRY(rig.runner->owned().size() == 1, 5000);
        // after a restart the saved record still says which VMs are its own
        Rig again(gate(), true, rig.registry);
        UPDRAFT_COMPARE(again.runner->owned().size(), std::size_t(1));
        UPDRAFT_COMPARE(again.runner->refusal({{named(VmEntry::Op::Delete, "lab02")}}), std::string());
        UPDRAFT_COMPARE(again.runner->refusal({{named(VmEntry::Op::Delete, "lab01")}}), std::string("not-ours"));
        UPDRAFT_COMPARE(rig.running, std::string());   // marked while c2 ran, cleared when it ended
        // a command cut off by a restart ends as failed (interrupted), once
        again.runner->resume("c3");
        UPDRAFT_COMPARE(again.results["c3"], (std::vector<std::string>{"failed", "interrupted", "the agent stopped while it ran; the VMs it made are kept as its own"}));
        UPDRAFT_COMPARE(again.running, std::string());
        again.results.clear();
        again.runner->resume({});
        REQUIRE(again.results.empty());
    }

    // A hypervisor that picks another MAC fails the entry (the VM is kept, as its own, so it can be deleted); the
    // first failure stops the rest.
    void failuresStopTheRest()
    {
        Rig rig;
        rig.fusion->mac = "00:50:56:3f:00:01";
        auto r = rig.run("c1", {createEntry("lab01"), createEntry("lab02", "fusion", "00:50:56:00:00:02")});
        UPDRAFT_COMPARE(r[0], std::string("failed"));
        UPDRAFT_COMPARE(r[1], std::string("mac"));
        UPDRAFT_COMPARE(r[2], std::string("fusion gave it 00:50:56:3f:00:01, not 00:50:56:00:12:34"));
        UPDRAFT_COMPARE(rig.fusion->calls, (std::vector<std::string>{"create lab01"}));
        UPDRAFT_TRY(base::Text::contains(rig.output["c1"], "lab02: skipped\n"), 5000);
        UPDRAFT_TRY(rig.runner->owned().size() == 1, 5000);
        rig.utm->createCode = "automation";
        r = rig.run("c2", {createEntry("lab03", "utm", "52:54:00:00:00:03")});
        UPDRAFT_COMPARE(r[1], std::string("automation"));
    }

    // Fusion: vmcli makes the VM and its disk, the entries go in one by one, vmrun starts it; the MAC is read back
    // from the .vmx file.
    void fusionArguments()
    {
        test::TempDir dir;
        std::vector<std::vector<std::string>> calls;
        const std::string vmx = FusionHost::vmxPath(dir.path(), "lab01");
        FusionHost host("/f/vmcli", "/f/vmrun", [&](const std::string &program, const std::vector<std::string> &args) {
            std::vector<std::string> call = {program};
            call.insert(call.end(), args.begin(), args.end());
            calls.push_back(call);
            if (args.size() > 5 && args[0] == "VM" && args[1] == "Create") {   // like vmcli: NAME.vmx in the -d folder
                base::Fs::makeDirs(args[5]);
                base::Fs::writeFileAtomic(base::Fs::utf8(base::Fs::path(args[5]) / (args[3] + ".vmx")), "displayName = \"lab01\"\n");
            }
            if (args.size() == 5 && args[3] == "ethernet0.address")
                base::Fs::writeFileAtomic(vmx, base::Fs::readFile(vmx, 1 << 20).value_or("") + "ethernet0.address = \"00:50:56:00:12:34\"\n");
            return ok();
        });
        const std::string boot = dir.filePath("boot.img");
        base::Fs::writeFileAtomic(boot, std::string(4096, 'x'));
        VmCreate c{createEntry("lab01"), dir.path(), {}, boot, {"vmnet1", ""}};
        const VmCreated made = host.create(c);
        REQUIRE_MESSAGE(made.code.empty(), made.error);
        UPDRAFT_COMPARE(made.id, vmx);
        UPDRAFT_COMPARE(made.mac, std::string("00:50:56:00:12:34"));
        using V = std::vector<std::string>;
        UPDRAFT_COMPARE(calls[0], (V{"/f/vmcli", "VM", "Create", "-n", "lab01", "-d", base::Fs::utf8(base::Fs::path(vmx).parent_path()), "-c", "arm-debian12-64"}));
        UPDRAFT_COMPARE(calls[1], (V{"/f/vmcli", vmx, "Disk", "Create", "-f", base::Fs::utf8(base::Fs::path(vmx).parent_path() / "lab01.vmdk"), "-a",
                                     "lsilogic", "-s", "20GB", "-t", "0"}));
        std::vector<std::string> entries;
        for (std::size_t i = 2; i < calls.size(); ++i) entries.push_back(calls[i][4] + "=" + calls[i][5]);
        UPDRAFT_COMPARE(entries, (V{"memsize=2048", "numvcpus=2", "firmware=efi", "nvme0.present=TRUE", "nvme0:0.present=TRUE", "nvme0:0.fileName=lab01.vmdk",
                                    "ethernet0.present=TRUE", "ethernet0.virtualDev=e1000e", "ethernet0.connectionType=custom", "ethernet0.vnet=vmnet1",
                                    "ethernet0.addressType=static", "ethernet0.address=00:50:56:00:12:34", "sata0.present=TRUE", "sata0:0.present=TRUE",
                                    "sata0:0.fileName=updraft-boot.vmdk"}));
        const std::string descriptor = base::Fs::readFile(base::Fs::utf8(base::Fs::path(vmx).parent_path() / "updraft-boot.vmdk"), 4096).value_or("");
        REQUIRE(base::Text::contains(descriptor, "RW 8 FLAT \"updraft-boot.img\" 0\n"));
        REQUIRE(base::Text::contains(descriptor, "createType=\"monolithicFlat\""));
        UPDRAFT_COMPARE(host.create(c).code, std::string("exists"));   // never over a VM that is already there
        calls.clear();
        REQUIRE(host.start(vmx).empty());
        REQUIRE(host.remove(vmx).empty());
        REQUIRE(!base::Fs::existsAny(base::Fs::utf8(base::Fs::path(vmx).parent_path())));   // the bundle it made goes too
        UPDRAFT_COMPARE(calls, (std::vector<V>{{"/f/vmrun", "-T", "fusion", "start", vmx, "nogui"}, {"/f/vmrun", "-T", "fusion", "stop", vmx, "hard"},
                                               {"/f/vmrun", "-T", "fusion", "deleteVM", vmx}}));
        auto t = createEntry("lab02");
        t.spec.reset();
        t.templateName = "debian-base";
        calls.clear();
        host.create({t, dir.path(), "/vms/base.vmx", {}, {"nat", ""}});
        UPDRAFT_COMPARE(calls[0], (V{"/f/vmrun", "-T", "fusion", "clone", "/vms/base.vmx", FusionHost::vmxPath(dir.path(), "lab02"), "full", "-cloneName=lab02"}));
        UPDRAFT_COMPARE(FusionHost::guestType({"amd64", 1, 512, 4, "rhel"}), std::string("rhel9-64"));
        UPDRAFT_COMPARE(FusionHost::guestType({"arm64", 4, 4096, 64, "windows"}), std::string("arm-windows11-64"));
        auto win = createEntry("win01");
        win.spec = fleet::VmSpec{"arm64", 4, 4096, 64, "windows"};
        std::vector<std::string> winEntries;
        for (const auto &[k, v] : FusionHost::entries({win, dir.path(), {}, boot, {"vmnet8", ""}}, true)) winEntries.push_back(k + "=" + v);
        // iPXE and wimboot are unsigned, and Windows on arm64 has a driver for vmxnet3 only
        REQUIRE(std::count(winEntries.begin(), winEntries.end(), "uefi.secureBoot.enabled=FALSE") == 1);
        REQUIRE(std::count(winEntries.begin(), winEntries.end(), "ethernet0.virtualDev=vmxnet3") == 1);
        UPDRAFT_COMPARE(FusionHost::macFrom("ethernet0.addressType = \"static\"\nethernet0.address = \"00:50:56:0A:BB:CC\"\n"), std::string("00:50:56:0a:bb:cc"));
    }

    // UTM: fixed scripts, every value an argument after them (never inside the script), the id and MAC read back,
    // and macOS's automation refusal named for what it is.
    void utmArguments()
    {
        std::vector<std::string> args;
        base::Process::Outcome next = ok("A1B2-C3 52:54:00:00:00:02\n");
        UtmHost host([&](const std::string &program, const std::vector<std::string> &a) {
            UPDRAFT_COMPARE(program, std::string("/usr/bin/osascript"));
            args = a;
            return next;
        });
        auto e = createEntry("lab02", "utm", "52:54:00:00:00:02");
        e.spec->memoryMib = 4096;
        const VmCreated made = host.create({e, "/d", {}, "/d/lab02-boot.img", {"", "bridged:en0"}});
        UPDRAFT_COMPARE(made.id, std::string("A1B2-C3"));
        UPDRAFT_COMPARE(made.mac, std::string("52:54:00:00:00:02"));
        const std::vector<std::string> values(args.end() - 10, args.end());
        UPDRAFT_COMPARE(values, (std::vector<std::string>{"lab02", "aarch64", "4096", "2", "20480", "bridged", "en0", "52:54:00:00:00:02", "/d/lab02-boot.img", "debian"}));
        for (std::size_t i = 0; i + 10 < args.size(); i += 2) {
            UPDRAFT_COMPARE(args[i], std::string("-e"));
            REQUIRE(!base::Text::contains(args[i + 1], "lab02"));   // the script never holds a value
        }
        REQUIRE(base::Text::contains(base::Text::join(args, "\n"), "make new virtual machine with properties {backend:qemu"));
        REQUIRE(base::Text::contains(base::Text::join(args, "\n"), "interface:NVMe"));   // Windows Setup's only choice on arm64
        REQUIRE(base::Text::contains(base::Text::join(args, "\n"), "virtio-ramfb"));    // a VM made by script has no display otherwise
        next.exitCode = 1;
        next.errorOutput = "execution error: Not authorized to send Apple events to UTM. (-1743)";
        const VmCreated denied = host.create({e, "/d", {}, {}, {"", "shared"}});
        UPDRAFT_COMPARE(denied.code, std::string("automation"));
        REQUIRE(!host.start("A1B2-C3").empty());
        next = ok();
        REQUIRE(host.remove("A1B2-C3").empty());
        UPDRAFT_COMPARE(args.back(), std::string("A1B2-C3"));
        REQUIRE(base::Text::contains(base::Text::join(args, "\n"), "delete vm"));
        UPDRAFT_COMPARE(UtmHost::networkValues({"", "host"}), (std::pair<std::string, std::string>{"host", ""}));
    }

    // The executor's first result, and the owner's settings as the config reader takes them.
    void executorAndConfig()
    {
        Rig rig;
        class Target : public CommandTarget {
        public:
            explicit Target(VmRunner &r) : m_r(r) {}
            void checkNow() override {}
            void setPaused(bool) override {}
            std::string deferralReason() const override { return {}; }
            std::vector<std::string> productNames() const override { return {}; }
            void acceptLicense(const std::string &, const std::string &) override {}
            bool install(const std::string &, const std::string &) override { return false; }
            bool rollback(const std::string &, const std::string &) override { return false; }
            std::string vmsRefusal(const Vms &v) const override { return m_r.refusal(v); }
            bool startVms(const fleet::Command &c) override { return m_r.start(c.id, c.vms); }
        private:
            VmRunner &m_r;
        } target(*rig.runner);
        CommandExecutor ex(target);
        fleet::Command c;
        c.id = "c-x";
        c.action = fleet::CommandAction::Vm;
        c.vms.vms = {named(VmEntry::Op::Start, "nobody")};
        const auto refused = ex.run(c);
        UPDRAFT_COMPARE(refused.code, std::string("not-ours"));
        c.vms.vms = {createEntry("lab09")};
        UPDRAFT_COMPARE(ex.run(c).code, std::string("started"));
        UPDRAFT_TRY(rig.results.contains("c-x"), 20000);
        std::string err;
        const auto cfg = AgentConfig::fromJson(R"({"policy_repo":"a/b","public_key":"K","machine_id":"m","platform":"macos-arm64","state_dir":"/s","ipc_name":"i",)"
                                               R"("vms":{"enabled":true,"hypervisors":["fusion","utm"],"templates":{"debian-base":"/v/b.vmx"},)"
                                               R"("networks":{"lab":{"fusion":"vmnet1","utm":"bridged:en0"}},"max_vms":4}})", &err);
        REQUIRE_MESSAGE(cfg, err);
        UPDRAFT_COMPARE(cfg->vms.dir, std::string("/s/vms"));
        UPDRAFT_COMPARE(cfg->vms.networks.at("lab").utm, std::string("bridged:en0"));
        UPDRAFT_COMPARE(cfg->vms.maxVms, 4);
        const std::vector<std::pair<std::string, std::string>> bad = {
            {R"({"hypervisors":["parallels"]})", "vms.hypervisors"},
            {R"({"dir":"vms"})", "vms.dir must be an absolute path"},
            {R"({"networks":{"lab":{"fusion":"vmnet1; rm"}}})", ".fusion must be"},
            {R"({"networks":{"lab":{"utm":"bridged:en0 x"}}})", ".utm must be"},
            {R"({"max_vms":0})", "vms limits"},
            {R"({"templates":{"Bad Name":"/v.vmx"}})", "vms.templates"},
        };
        for (const auto &[vms, expect] : bad) {
            REQUIRE_MESSAGE(!AgentConfig::fromJson(R"({"policy_repo":"a/b","public_key":"K","machine_id":"m","platform":"macos-arm64","state_dir":"/s","ipc_name":"i","vms":)" + vms + "}", &err), vms);
            REQUIRE_MESSAGE(err.find(expect) != std::string::npos, err);
        }
    }
};

UPDRAFT_CASE(TstVms, payloadsAreChecked)
UPDRAFT_CASE(TstVms, theOwnersGate)
UPDRAFT_CASE(TstVms, createsStartsAndDeletesItsOwn)
UPDRAFT_CASE(TstVms, failuresStopTheRest)
UPDRAFT_CASE(TstVms, fusionArguments)
UPDRAFT_CASE(TstVms, utmArguments)
UPDRAFT_CASE(TstVms, executorAndConfig)
