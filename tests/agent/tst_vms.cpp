// Virtual machines: the signed vm payload, the owner's gate, the record of the agent's own VMs, and the exact
// arguments Fusion's and UTM's tools get. Nothing here runs a hypervisor: a fake host records what it is asked.
#include "RootText.h"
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

#include <algorithm>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

using namespace updraft;
using namespace updraft::agent;
using fleet::VmEntry;
using fleet::Vms;

namespace
{

// Records every call; a VM gets the MAC it asked for unless `mac` says otherwise.
class FakeHost : public VmHost
{
public:
    std::vector<std::string> calls;
    std::string mac, createCode, startError, suspendError, removeError;
    bool unfinished = false;
    std::vector<VmCreate> made;
    std::string format;
    std::vector<VmOther> there;

    std::optional<std::vector<VmOther>> others(std::string*) override { return there; }

    std::string diskFormat() const override { return format; }

    VmCreated create(const VmCreate& c) override
    {
        calls.push_back("create " + c.entry.name + (c.bootDisk.empty() ? "" : " +boot"));
        made.push_back(c);

        if (!createCode.empty())
        {
            return { {}, {}, createCode, "it broke" };
        }

        return { "id-" + c.entry.name, mac.empty() ? c.entry.mac : mac, {}, {}, unfinished };
    }

    std::string start(const std::string& id) override
    {
        calls.push_back("start " + id);
        return startError;
    }

    std::string stop(const std::string& id) override
    {
        calls.push_back("stop " + id);
        return {};
    }

    std::string suspend(const std::string& id) override
    {
        calls.push_back("suspend " + id);
        return suspendError;
    }

    std::string resume(const std::string& id) override
    {
        calls.push_back("resume " + id);
        return {};
    }

    std::string remove(const std::string& id) override
    {
        calls.push_back("delete " + id);
        return removeError;
    }
};

// A host with snapshots, as a small model: what it lists, whether the VM runs, its files, and what goes wrong.
class SnapshotHost : public FakeHost
{
public:
    std::vector<std::string> names;
    int stopLag = 0; // how often it is still listed as running after a stop
    bool listReadable = true, stopWorks = true, takeListsNothing = false;
    VmPower state = VmPower::Running, afterRevert = VmPower::Suspended;
    std::optional<VmSpace> files = VmSpace
    {
        {
            { "a.vmdk", kGib }
        },
        0,
        0,
        2 * kGib,
        100 * kGib
    };
    std::string takeError, revertError, dropError;
    std::int64_t disk = -1;

    VmSource source(const std::string& id) override
    {
        VmSource s = VmHost::source(id);
        s.diskBytes = disk;
        return s;
    }

    static constexpr std::int64_t kGib = std::int64_t(1) << 30;

    std::string snapshotsUnsupported() const override { return {}; }

    VmPower power(const std::string&) override
    {
        return state == VmPower::Stopped && stopLag > 0 && stopLag-- ? VmPower::Running : state;
    }

    std::optional<VmSpace> space(const std::string&) override { return files; }

    std::optional<std::vector<std::string>> snapshots(const std::string&, std::string* why) override
    {
        if (listReadable)
        {
            return names;
        }

        if (why)
        {
            *why = "cut off";
        }

        return std::nullopt;
    }

    std::string stop(const std::string& id) override
    {
        calls.push_back("stop " + id);

        if (stopWorks)
        {
            state = VmPower::Stopped;
        }

        return stopWorks ? std::string() : std::string("exit 255");
    }

    std::string takeSnapshot(const std::string& id, const std::string& name) override
    {
        calls.push_back("snapshot " + id + " " + name);

        if (!takeError.empty())
        {
            return takeError;
        }

        if (takeListsNothing)
        {
            return {};
        }

        names.push_back(name);
        const std::string n = std::to_string(names.size());
        files->files["a-00000" + n + ".vmdk"] = 1 << 20;

        if (state != VmPower::Stopped)
        {
            files->files["a-Snapshot" + n + ".vmem"] = 2 * kGib;
        }

        return {};
    }

    std::string revertTo(const std::string& id, const std::string& name) override
    {
        calls.push_back("revert " + id + " " + name);

        if (revertError.empty())
        {
            state = afterRevert;
        }

        return revertError;
    }

    std::string deleteSnapshot(const std::string& id, const std::string& name) override
    {
        calls.push_back("drop " + id + " " + name);

        if (dropError.empty())
        {
            std::erase(names, name);
        }

        return dropError;
    }
};

AgentConfig::Vms gate()
{
    AgentConfig::Vms g;
    g.enabled = true;
    g.hypervisors = { "fusion", "utm" };

    g.templates =
    {
        {
            "debian-base",
            "/vms/base.vmwarevm/base.vmx"
        }
    };

    g.networks =
    {
        {
            "lab",
            { "vmnet1", "host" }
        },
        {
            "fusion-only",
            { "nat", "" }
        }
    };

    g.maxVms = 3;
    return g;
}

VmEntry createEntry(const std::string& name, const std::string& hv = "fusion",
                    const std::string& mac = "00:50:56:00:12:34")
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

VmEntry named(VmEntry::Op op, const std::string& name)
{
    VmEntry e;
    e.op = op;
    e.name = name;
    return e;
}

VmEntry shot(VmEntry::Op op, const std::string& name, const std::string& snapshot)
{
    VmEntry e = named(op, name);
    e.snapshot = snapshot;
    return e;
}

struct Rig
{
    test::TempDir dir;
    std::shared_ptr<FakeHost> fusion = std::make_shared<FakeHost>(), utm = std::make_shared<FakeHost>(),
                              proxmox = std::make_shared<FakeHost>();
    std::map<std::string, std::vector<std::string>> results;
    std::map<std::string, std::string> output;
    std::string registry, running = "none yet", imageBytes = "3221225472";
    std::unique_ptr<VmRunner> runner;

    explicit Rig(AgentConfig::Vms config = gate(), bool user = true, const std::string& saved = {},
                 std::shared_ptr<FakeHost> fusionHost = {})
    {
        if (fusionHost)
        {
            fusion = fusionHost;
        }

        VmRunner::Options o;
        o.config = std::move(config);
        o.config.dir = dir.path();
        o.userScope = user;
        o.imageTool = [this](const std::string&, const std::vector<std::string>& a)
        {
            base::Process::Outcome done;
            done.started = true;
            done.exitCode = 0;

            if (a[0] == "info")
            {
                done.output = R"({"filename":")" + a.back() +
                              R"(","format":"qcow2","actual-size":1000,"virtual-size":)" + imageBytes + "}";
            }
            else
            {
                REQUIRE(base::Fs::writeFileAtomic(a[0] == "create" ? a[4] : a.back(), "disk"));
            }

            return done;
        };

        o.hosts =
        {
            {
                "fusion",
                fusion
            },
            {
                "utm",
                utm
            },
            {
                "proxmox",
                proxmox
            }
        };

        VmRunner::Host h;
        h.chunk = [this](const std::string& id, const ScriptChunk& c)
        {
            output[id] += c.data;
        };

        h.result = [this](const std::string& id, const std::string& outcome, const std::string& code,
                          const std::string& detail)
        {
            results[id] = { outcome, code, detail };
        };

        h.save = [this](const std::string& r)
        {
            registry = r;
        };

        h.running = [this](const std::string& id)
        {
            running = id;
        };

        runner = std::make_unique<VmRunner>(test::TestLoop::loop(), std::move(o), std::move(h), saved);
    }

    std::vector<std::string> run(const std::string& id, std::vector<VmEntry> entries)
    {
        REQUIRE(runner->start(id, { std::move(entries) }));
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

class TstVms
{
public:
    // Everything that reaches a hypervisor's command line is checked: names, MACs (Fusion's own range), sizes, ops.
    void payloadsAreChecked()
    {
        const auto read = [](const std::string& json, std::string* why)
        {
            Vms v;
            const auto parsed = base::Json::parse(json);
            return parsed && Vms::read(*parsed, &v, why);
        };

        std::string why;
        REQUIRE_MESSAGE(
            read(
                R"([{"op":"create","name":"lab01","hypervisor":"fusion","spec":{"arch":"arm64","cpus":2,"memory_mib":2048,"disk_gib":20},)"
                R"("mac":"00:50:56:00:12:34","network":"lab"},{"op":"stop","name":"lab02"},{"op":"suspend","name":"lab03"},{"op":"resume","name":"lab04"},)"
                R"({"op":"snapshot","name":"lab05","snapshot":"before-2-1-0"},{"op":"revert","name":"lab06","snapshot":"x"},{"op":"delete-snapshot","name":"lab07","snapshot":"x"}])",
                &why),
            why);

        const std::vector<std::pair<std::string, std::string>> bad =
        {
            {
                R"([])",
                "1 to 32"
            },
            {
                R"([{"op":"reboot","name":"a"}])",
                "op must be"
            },
            {
                R"([{"op":"suspend","name":"a","hypervisor":"fusion"}])",
                "only for create"
            },
            {
                R"([{"op":"snapshot","name":"a"}])",
                ".snapshot must be"
            },
            {
                R"([{"op":"revert","name":"a","snapshot":""}])",
                ".snapshot must be"
            },
            {
                R"([{"op":"revert","name":"a","snapshot":7}])",
                ".snapshot must be"
            },
            {
                R"([{"op":"revert","name":"a","snapshot":"-x"}])",
                ".snapshot must be"
            },
            {
                R"([{"op":"revert","name":"a","snapshot":"a/b"}])",
                ".snapshot must be"
            },
            {
                R"([{"op":"revert","name":"a","snapshot":"a\nb"}])",
                ".snapshot must be"
            },
            {
                R"([{"op":"delete-snapshot","name":"a","snapshot":"abcdefghijabcdefghijabcdefghijabc"}])",
                ".snapshot must be"
            },
            {
                R"([{"op":"delete-snapshot","name":"a","snapshot":"x","children":true}])",
                "children is only for create"
            },
            {
                R"([{"op":"stop","name":"a","snapshot":"x"}])",
                "snapshot is only for"
            },
            {
                R"([{"op":"create","name":"a","snapshot":"x","hypervisor":"utm","spec":{},"mac":"52:54:00:00:00:01","network":"lab"}])",
                "snapshot is only for"
            },
            {
                R"([{"op":"stop","name":"Lab01"}])",
                ".name must be"
            },
            {
                R"([{"op":"stop","name":"../x"}])",
                ".name must be"
            },
            {
                R"([{"op":"stop","name":"a","mac":"00:50:56:00:00:01"}])",
                "only for create"
            },
            {
                R"([{"op":"create","name":"a","hypervisor":"parallels"}])",
                "hypervisor must be"
            },
            {
                R"([{"op":"create","name":"a","hypervisor":"fusion","mac":"00:50:56:00:00:01","network":"lab"}])",
                "either a template or a spec"
            },
            {
                R"([{"op":"create","name":"a","hypervisor":"fusion","spec":{},"template":"t","mac":"00:50:56:00:00:01","network":"lab"}])",
                "either a template or a spec"
            },
            {
                R"([{"op":"create","name":"a","hypervisor":"utm","copy_of":"b","template":"t","boot":"disk","mac":"52:54:00:00:00:01","network":"lab"}])",
                "not two of them"
            },
            {
                R"([{"op":"create","name":"a","hypervisor":"utm","copy_of":"b","spec":{},"boot":"disk","mac":"52:54:00:00:00:01","network":"lab"}])",
                "not two of them"
            },
            {
                R"([{"op":"create","name":"a","hypervisor":"utm","copy_of":"a","boot":"disk","mac":"52:54:00:00:00:01","network":"lab"}])",
                "the new VM itself"
            },
            {
                R"([{"op":"create","name":"a","hypervisor":"utm","copy_of":"Windows 11","boot":"disk","mac":"52:54:00:00:00:01","network":"lab"}])",
                ".copy_of must be"
            },
            {
                R"([{"op":"create","name":"a","hypervisor":"utm","copy_of":"b","mac":"52:54:00:00:00:01","network":"lab"}])",
                ".boot must be disk for a copy"
            },
            {
                R"([{"op":"stop","name":"a","copy_of":"b"}])",
                "only for create"
            },
            {
                R"([{"op":"stop","name":"a","image":"b"}])",
                "only for create"
            },
            {
                R"([{"op":"stop","name":"a","from_vm":"b"}])",
                "only for create"
            },
            {
                R"([{"op":"create","name":"a","hypervisor":"utm","from_vm":"","boot":"disk","mac":"52:54:00:00:00:01","network":"lab"}])",
                ".from_vm must be"
            },
            {
                R"([{"op":"create","name":"a","hypervisor":"utm","from_vm":"a\nb","boot":"disk","mac":"52:54:00:00:00:01","network":"lab"}])",
                ".from_vm must be"
            },
            {
                R"([{"op":"create","name":"a","hypervisor":"utm","from_vm":"Mine","copy_of":"b","boot":"disk","mac":"52:54:00:00:00:01","network":"lab"}])",
                "not two of them"
            },
            {
                R"([{"op":"create","name":"a","hypervisor":"utm","from_vm":"Mine","mac":"52:54:00:00:00:01","network":"lab"}])",
                ".boot must be disk for a copy"
            },
            {
                R"([{"op":"create","name":"a","hypervisor":"utm","image":"b","boot":"disk","mac":"52:54:00:00:00:01","network":"lab"}])",
                ".image must name"
            },
            {
                R"([{"op":"create","name":"a","hypervisor":"utm","image":"b","template":"t","boot":"disk","mac":"52:54:00:00:00:01","network":"lab"}])",
                ".image must name"
            },
            {
                R"([{"op":"create","name":"a","hypervisor":"utm","image":"../b","spec":{},"boot":"disk","mac":"52:54:00:00:00:01","network":"lab"}])",
                ".image must be"
            },
            {
                R"([{"op":"create","name":"a","hypervisor":"utm","image":"b","spec":{},"mac":"52:54:00:00:00:01","network":"lab"}])",
                ".boot must be disk for an image"
            },
            {
                R"([{"op":"create","name":"a","hypervisor":"tart","image":"b","spec":{},"boot":"disk","mac":"52:54:00:00:00:01","network":"lab"}])",
                "needs a template on tart"
            },
            {
                R"([{"op":"create","name":"a","hypervisor":"fusion","spec":{},"mac":"00:50:56:40:00:01","network":"lab"}])",
                "from 00:50:56:00:00:00"
            },
            {
                R"([{"op":"create","name":"a","hypervisor":"fusion","spec":{},"mac":"52:54:00:00:00:01","network":"lab"}])",
                "from 00:50:56:00:00:00"
            },
            {
                R"([{"op":"create","name":"a","hypervisor":"utm","spec":{},"mac":"01:54:00:00:00:01","network":"lab"}])",
                "unicast"
            },
            {
                R"([{"op":"create","name":"a","hypervisor":"utm","spec":{},"mac":"52:54:00:AA:00:01","network":"lab"}])",
                "lower-case"
            },
            {
                R"([{"op":"create","name":"a","hypervisor":"utm","spec":{"cpus":64},"mac":"52:54:00:00:00:01","network":"lab"}])",
                "cpus must be"
            },
            {
                R"([{"op":"create","name":"a","hypervisor":"utm","spec":{"memory_mib":100},"mac":"52:54:00:00:00:01","network":"lab"}])",
                "memory_mib"
            },
            {
                R"([{"op":"create","name":"a","hypervisor":"utm","spec":{"arch":"riscv"},"mac":"52:54:00:00:00:01","network":"lab"}])",
                "arch must be"
            },
            {
                R"([{"op":"create","name":"a","hypervisor":"utm","spec":{},"mac":"52:54:00:00:00:01","network":"Lab Net"}])",
                "network must name"
            },
            {
                R"([{"op":"create","name":"a","hypervisor":"utm","spec":{},"mac":"52:54:00:00:00:01","network":"lab","boot":"pxe"}])",
                "boot must be"
            },
            {
                R"([{"op":"stop","name":"a"},{"op":"start","name":"a"}])",
                "twice"
            },
            {
                R"([{"op":"create","name":"a","hypervisor":"hyperv","spec":{},"mac":"00:15:5d:00:00:01","network":"lab"}])",
                "boot must be disk on hyperv"
            },
            {
                R"([{"op":"create","name":"a","hypervisor":"libvirt","spec":{"guest":"windows","memory_mib":4096,"disk_gib":64},"mac":"52:54:00:00:00:01","network":"lab"}])",
                "needs arch amd64"
            },
            {
                R"([{"op":"create","name":"a","hypervisor":"tart","spec":{},"boot":"disk","mac":"52:54:00:00:00:01","network":"lab"}])",
                "needs a template on tart"
            },
            {
                R"([{"op":"create","name":"a","hypervisor":"tart","template":"base","mac":"52:54:00:00:00:01","network":"lab"}])",
                ".boot must be disk on tart"
            },
            {
                R"([{"op":"create","name":"a","hypervisor":"virtualbox","template":"base","mac":"08:00:27:00:00:01","network":"lab"}])",
                "boot must be disk for a template"
            },
            {
                R"([{"op":"create","name":"a","hypervisor":"xen","spec":{},"mac":"52:54:00:00:00:01","network":"lab"}])",
                "fusion, utm, libvirt, hyperv, tart, virtualbox, proxmox or qemu"
            },
            {
                R"([{"op":"create","name":"a","hypervisor":"utm","spec":{"guest":"windows","memory_mib":2048,"disk_gib":64},"mac":"52:54:00:00:00:01","network":"lab"}])",
                "windows needs"
            },
            {
                R"([{"op":"create","name":"a","hypervisor":"utm","spec":{"guest":"windows","memory_mib":4096,"disk_gib":32},"mac":"52:54:00:00:00:01","network":"lab"}])",
                "windows needs"
            },
            {
                R"([{"op":"create","name":"a","hypervisor":"utm","spec":{},"mac":"52:54:00:00:00:01","network":"lab"},)"
                R"({"op":"create","name":"b","hypervisor":"utm","spec":{},"mac":"52:54:00:00:00:01","network":"lab"}])",
                "two machines the MAC"
            },
        };

        for (const auto& [json, expect] : bad)
        {
            REQUIRE_MESSAGE(!read(json, &why), json);
            REQUIRE_MESSAGE(why.find(expect) != std::string::npos, why);
        }

        fleet::Command c;
        c.id = "cmd-vm";
        c.account = "alex";
        c.serial = 4;
        c.action = fleet::CommandAction::Vm;
        c.allMachines = true;
        c.expires = base::Time::now() + std::chrono::hours(1);

        c.vms.vms =
        {
            createEntry("lab01"), named(VmEntry::Op::Delete, "lab02"),
            shot(VmEntry::Op::Revert, "lab03", "before-2-1-0")
        };

        const auto back = fleet::CommandCodec::decode(fleet::CommandCodec::encode(c), &why);
        REQUIRE_MESSAGE(back, why);
        UPDRAFT_COMPARE(fleet::CommandCodec::encode(*back), fleet::CommandCodec::encode(c));
        UPDRAFT_COMPARE(back->vms.vms[0].spec->memoryMib, 2048);
        UPDRAFT_COMPARE(back->vms.vms[2].snapshot, std::string("before-2-1-0"));
    }

    // The owner's gate: nothing it did not name, within its limits, and only on the VMs this agent made.
    void theOwnersGate()
    {
        AgentConfig::Vms off = gate();
        off.enabled = false;
        UPDRAFT_COMPARE(Rig(off).runner->refusal({ { createEntry("a") } }), std::string("vms-off"));
        UPDRAFT_COMPARE(Rig(gate(), false).runner->refusal({ { createEntry("a") } }), std::string("needs-user"));
        AgentConfig::Vms fusionOnly = gate();
        fusionOnly.hypervisors = { "fusion" };
        UPDRAFT_COMPARE(Rig(fusionOnly).runner->refusal({ { createEntry("a", "utm", "52:54:00:00:00:01") } }),
                        std::string("hypervisor-off"));
        Rig rig;
        auto e = createEntry("a");
        e.spec.reset();
        e.templateName = "ubuntu-base";
        UPDRAFT_COMPARE(rig.runner->refusal({ { e } }), std::string("template"));
        e.templateName = "debian-base";
        UPDRAFT_COMPARE(rig.runner->refusal({ { e } }), std::string());
        e = createEntry("a", "utm", "52:54:00:00:00:01");
        e.network = "fusion-only"; // no UTM network under that name
        UPDRAFT_COMPARE(rig.runner->refusal({ { e } }), std::string("network"));
        e.network = "nowhere";
        UPDRAFT_COMPARE(rig.runner->refusal({ { e } }), std::string("network"));
        e = createEntry("a");
        e.spec->memoryMib = 16384;
        UPDRAFT_COMPARE(rig.runner->refusal({ { e } }), std::string("limit"));
        UPDRAFT_COMPARE(rig.runner->refusal(
        {
            {
                createEntry("a"), createEntry("b", "fusion", "00:50:56:00:00:02"),
                createEntry("c", "fusion", "00:50:56:00:00:03"), createEntry("d", "fusion", "00:50:56:00:00:04")
            }
        }),
                        std::string("limit"));
        e = createEntry("a");
        e.boot = "ipxe-disk"; // no boot server here
        UPDRAFT_COMPARE(rig.runner->refusal({ { e } }), std::string("boot"));
        UPDRAFT_COMPARE(rig.runner->refusal({ { named(VmEntry::Op::Delete, "someone-elses") } }),
                        std::string("not-ours"));
    }

    // The system agent drives a Proxmox server, which it reaches with a token, and none of this machine's own hypervisors,
    // not even for a VM its record says is its own. One entry it may not run refuses the whole command.
    void theSystemAgentDrivesProxmoxOnly()
    {
        AgentConfig::Vms c = gate();
        c.hypervisors = { "fusion", "utm", "proxmox" };
        c.networks["lab"].proxmox = "vmbr1";
        c.pictures = true;
        Rig rig(c, false, R"([{"name":"old","hypervisor":"fusion","id":"id-old"}])");
        const VmEntry good = createEntry("lab01", "proxmox", "bc:24:11:00:00:01");
        UPDRAFT_COMPARE(rig.runner->refusal({ { createEntry("a") } }), std::string("needs-user"));
        UPDRAFT_COMPARE(rig.runner->refusal({ { good, createEntry("a", "utm", "52:54:00:00:00:01") } }),
                        std::string("needs-user"));

        for (const VmEntry& e :
        {
            named(VmEntry::Op::Start, "old"), named(VmEntry::Op::Delete, "old"), shot(VmEntry::Op::Revert, "old", "x")
        })
        {
            UPDRAFT_COMPARE(rig.runner->refusal({ { good, e } }), std::string("needs-user"));
        }

        VmRunner::Picture job;
        UPDRAFT_COMPARE(rig.runner->picture("old", &job), std::string("needs-user"));
        UPDRAFT_COMPARE(rig.runner->refusal({ { named(VmEntry::Op::Delete, "someone-elses") } }),
                        std::string("not-ours"));
        REQUIRE(!rig.runner->start("c0", { { good, createEntry("a") } }));

        UPDRAFT_COMPARE(rig.run("c1", { good })[0], std::string("applied"));
        UPDRAFT_TRY(rig.runner->owned().size() == 2, 5000);
        UPDRAFT_COMPARE(rig.run("c2", { named(VmEntry::Op::Delete, "lab01") })[0], std::string("applied"));
        UPDRAFT_COMPARE(rig.proxmox->calls.front(), std::string("create lab01"));
        REQUIRE((rig.fusion->calls.empty() && rig.utm->calls.empty()));

        c.hypervisors = { "fusion" }; // the owner's list still decides
        UPDRAFT_COMPARE(Rig(c, false).runner->refusal({ { good } }), std::string("hypervisor-off"));
    }

    // Only while the owner allows it, only what is off and has that name alone; the original never becomes the agent's.
    void anyVmIsCopiedOnlyWhereAllowed()
    {
        VmEntry e = createEntry("lab01");
        e.spec.reset();
        e.fromVm = "Windows 11";
        UPDRAFT_COMPARE(Rig().runner->refusal({ { e } }), std::string("copy-off"));
        AgentConfig::Vms c = gate();
        c.copyAny = true;
        Rig rig(c);
        rig.fusion->there =
        {
            {
                "Windows 11",
                "/v/w.vmx",
                {},
                VmPower::Stopped
            },
            {
                "Twin",
                "/v/a.vmx",
                {},
                VmPower::Stopped
            },
            {
                "Twin",
                "/v/b.vmx",
                {},
                VmPower::Stopped
            },
            {
                "Busy",
                "/v/c.vmx",
                {},
                VmPower::Running
            },
            {
                "Huge",
                {},
                "id-huge",
                VmPower::Stopped,
                { std::int64_t(1) << 50, 1, 1 }
            },
            {
                "Odd",
                "/v/o.vmx",
                {},
                VmPower::Unknown
            }
        };
        int n = 0;
        const auto code = [&](const std::string& name)
        {
            e.fromVm = name;
            return rig.run("c" + std::to_string(++n), { e })[1];
        };

        UPDRAFT_COMPARE(code("windows 11"), std::string("no-source"));
        UPDRAFT_COMPARE(code("Twin"), std::string("source-ambiguous"));
        UPDRAFT_COMPARE(code("Busy"), std::string("source-on"));
        UPDRAFT_COMPARE(code("Huge"), std::string("source-disk"));
        UPDRAFT_COMPARE(code("Odd"), std::string("source-state"));
        REQUIRE((rig.fusion->made.empty() && rig.fusion->calls.empty()));
        UPDRAFT_COMPARE(code("Windows 11"), std::string());
        UPDRAFT_COMPARE(rig.fusion->made.front().templateRef, std::string("/v/w.vmx"));
        UPDRAFT_TRY(rig.runner->owned().size() == 1, 5000);
        UPDRAFT_COMPARE(rig.runner->owned().front().name, std::string("lab01"));
        UPDRAFT_COMPARE(rig.runner->refusal({ { named(VmEntry::Op::Delete, "w") } }), std::string("not-ours"));

        UPDRAFT_COMPARE(rig.runner->others().size(), std::size_t(0));
        rig.runner->look();
        rig.runner->look(); // one at a time
        UPDRAFT_TRY(rig.runner->others().size() == 1, 5000);
        UPDRAFT_COMPARE(rig.runner->others().at("fusion").size(), std::size_t(6));
        Rig off;
        off.fusion->there = rig.fusion->there;
        off.runner->look();
        test::TestLoop::runFor(std::chrono::milliseconds(50));
        REQUIRE(off.runner->others().empty());
    }

    // The disk and the seed disk are made for the host and gone afterwards, whatever came of it.
    void anImageBecomesADisk()
    {
        test::TempDir files;
        REQUIRE(base::Fs::writeFileAtomic(files.path() + "/user-data", "#cloud-config\n"));
        AgentConfig::Vms c = gate();
        c.hypervisors.push_back("proxmox");
        c.maxVms = 9;
        c.networks["lab"].proxmox = "vmbr0";

        c.images =
        {
            {
                "debian-13",
                { "/i/debian.qcow2", "qcow2", "", "" }
            },
            {
                "seeded",
                { "/i/debian.qcow2", "qcow2", files.path() + "/user-data", "local:import/d.qcow2" }
            },
            {
                "there",
                { "", "", "", "local:import/d.qcow2" }
            }
        };

        const auto host = std::make_shared<SnapshotHost>();
        host->state = VmPower::Stopped;
        Rig rig(c, true, {}, host);
        VmEntry e = createEntry("lab01");
        const auto why = [&](const std::string& image, const std::string& hypervisor)
        {
            e.image = image;
            e.hypervisor = hypervisor;
            return rig.runner->refusal({ { e } });
        };

        UPDRAFT_COMPARE(why("other", "fusion"), std::string("image"));
        UPDRAFT_COMPARE(why("there", "fusion"), std::string("image"));
        UPDRAFT_COMPARE(why("debian-13", "proxmox"), std::string("image"));
        UPDRAFT_COMPARE(why("seeded", "proxmox"), std::string("image-seed"));
        UPDRAFT_COMPARE(why("there", "proxmox"), std::string());
        UPDRAFT_COMPARE(why("debian-13", "fusion"), std::string());

        rig.fusion->format = "vmdk";
        const auto done = rig.run("c1", { e });
        UPDRAFT_COMPARE(done[0] + done[2], std::string("applied"));
        const VmCreate made = rig.fusion->made.front();
        REQUIRE((made.disk == rig.dir.path() + "/lab01-disk.vmdk" && made.bootDisk.empty() && made.image.empty()));
        REQUIRE(!base::Fs::existsAny(made.disk));
        REQUIRE(base::Text::contains(rig.output["c1"], "20 GiB, from debian-13"));
#ifdef _WIN32
        return; // nothing there makes a seed disk (BootDisk)
#endif
        // What cloud-init set up gets a seed disk with its own name when it is copied, and so does a copy of the copy.
        e.name = "lab05";
        e.image = "seeded";
        e.mac = "00:50:56:00:00:15";
        UPDRAFT_COMPARE(rig.run("s1", { e })[0], std::string("applied"));
        VmEntry copy = copyEntry("lab06", "lab05", "00:50:56:00:00:16"),
                again = copyEntry("lab07", "lab06", "00:50:56:00:00:17"),
                plain = copyEntry("lab08", "lab01", "00:50:56:00:00:18");
        UPDRAFT_TRY(rig.runner->owned().size() == 2, 5000);

        for (const VmEntry& one : { copy, again, plain })
        {
            UPDRAFT_COMPARE(rig.run("s-" + one.name, { one })[1], std::string());
        }

        const std::size_t n = rig.fusion->made.size();

        for (const std::size_t at : { n - 4, n - 3, n - 2 })
        {
            REQUIRE(rig.fusion->made[at].bootDisk.ends_with("-seed.img"));
        }

        REQUIRE((rig.fusion->made[n - 3].sourceHasBootDisk && rig.fusion->made.back().bootDisk.empty()));
        REQUIRE((VmRunner::registryFrom(rig.registry).size() == 5 && VmRunner::registryFrom(rig.registry)[2].seeded));

        e.name = "lab02";
        e.image = "debian-13";
        e.spec->diskGib = 4;
        e.mac = "00:50:56:00:00:09";
        rig.imageBytes = "9999999999999";
        UPDRAFT_COMPARE(rig.run("c2", { e })[1], std::string("image-size"));
        UPDRAFT_COMPARE(rig.fusion->made.size(), n); // the host was not even asked
        e.image = "there";
        e.hypervisor = "proxmox";
        UPDRAFT_COMPARE(rig.run("c3", { e })[0], std::string("applied"));
        UPDRAFT_COMPARE(rig.proxmox->made.front().image, std::string("local:import/d.qcow2"));
    }

    // Created, started, recorded (and saved at once); then stopped and deleted by the record's id, never by name.
    void createsStartsAndDeletesItsOwn()
    {
        Rig rig;
        auto r = rig.run("c1", { createEntry("lab01"), createEntry("lab02", "utm", "52:54:00:00:00:02") });
        UPDRAFT_COMPARE(r[0], std::string("applied"));
        UPDRAFT_COMPARE(rig.fusion->calls, (std::vector<std::string>{ "create lab01", "start id-lab01" }));
        UPDRAFT_COMPARE(rig.utm->calls, (std::vector<std::string>{ "create lab02", "start id-lab02" }));
        UPDRAFT_TRY(rig.runner->owned().size() == 2, 5000);
        REQUIRE(base::Text::contains(
            rig.registry,
            R"({"hypervisor":"fusion","id":"id-lab01","last":"started","name":"lab01","snapshots":{"taken":[],"total":0}})"));
        UPDRAFT_TRY(base::Text::contains(rig.output["c1"], "lab02: started\n"), 5000);
        REQUIRE(base::Text::contains(
            rig.output["c1"],
            "lab01: created on fusion (arm64, 2 CPUs, 2048 MiB, 20 GiB), 00:50:56:00:12:34 on lab\n"));
        UPDRAFT_COMPARE(rig.runner->refusal({ { createEntry("lab01", "fusion", "00:50:56:00:00:09") } }),
                        std::string("exists"));
        r = rig.run("c2", { named(VmEntry::Op::Stop, "lab01"), named(VmEntry::Op::Delete, "lab01") });
        UPDRAFT_COMPARE(r[0], std::string("applied"));
        UPDRAFT_COMPARE(rig.fusion->calls.back(), std::string("delete id-lab01"));
        UPDRAFT_TRY(rig.runner->owned().size() == 1, 5000);
        // after a restart the saved record still says which VMs are its own
        Rig again(gate(), true, rig.registry);
        UPDRAFT_COMPARE(again.runner->owned().size(), std::size_t(1));
        UPDRAFT_COMPARE(again.runner->refusal({ { named(VmEntry::Op::Delete, "lab02") } }), std::string());
        UPDRAFT_COMPARE(again.runner->refusal({ { named(VmEntry::Op::Delete, "lab01") } }), std::string("not-ours"));
        UPDRAFT_COMPARE(rig.running, std::string()); // marked while c2 ran, cleared when it ended
        // a command cut off by a restart ends as failed (interrupted), once
        again.runner->resume("c3");
        UPDRAFT_COMPARE(
            again.results["c3"],
            (std::vector<std::string>
            {
                "failed", "interrupted",
                "the agent stopped while it ran; the VMs it made are kept as its own, and a snapshot or revert it was doing may be half done"
            }));
        UPDRAFT_COMPARE(again.running, std::string());
        again.results.clear();
        again.runner->resume({});
        REQUIRE(again.results.empty());
    }

    // Suspend and resume reach the hypervisor by the record's id; the record keeps what was last done to each VM (what
    // the console shows as "last action", never as its state), and a failed suspend leaves it as it was.
    void suspendsAndResumesItsOwn()
    {
        Rig rig;
        rig.run("c1", { createEntry("lab01") });
        auto r = rig.run("c2", { named(VmEntry::Op::Suspend, "lab01") });
        UPDRAFT_COMPARE(r[0], std::string("applied"));
        UPDRAFT_COMPARE(rig.fusion->calls.back(), std::string("suspend id-lab01"));
        UPDRAFT_TRY(rig.runner->owned().size() == 1 && rig.runner->owned()[0].lastOp == "suspended", 5000);
        REQUIRE(base::Text::contains(rig.output["c2"], "lab01: suspended\n"));
        r = rig.run("c3", { named(VmEntry::Op::Resume, "lab01") });
        UPDRAFT_COMPARE(rig.fusion->calls.back(), std::string("resume id-lab01"));
        UPDRAFT_TRY(rig.runner->owned()[0].lastOp == "resumed", 5000);
        rig.fusion->suspendError = "vmrun suspend: exit 255 (the VM is not running)";
        r = rig.run("c4", { named(VmEntry::Op::Suspend, "lab01") });
        UPDRAFT_COMPARE(r[0], std::string("failed"));
        UPDRAFT_COMPARE(r[1], std::string("tool"));
        UPDRAFT_COMPARE(rig.runner->owned()[0].lastOp, std::string("resumed"));
        REQUIRE(base::Text::contains(rig.registry, R"("last":"resumed")"));
        UPDRAFT_COMPARE(rig.runner->refusal({ { named(VmEntry::Op::Suspend, "someone-elses") } }),
                        std::string("not-ours"));
        // a saved record with an unknown or missing last action reads back as not known
        const auto back = VmRunner::registryFrom(
            R"([{"name":"a","hypervisor":"utm","id":"X","last":"exploded"},{"name":"b","hypervisor":"utm","id":"Y"}])");
        REQUIRE(back.size() == 2);
        REQUIRE((back[0].lastOp.empty() && back[1].lastOp.empty()));
        // a vm command never stops or pauses part-way: the runner says it runs, so the agent refuses (see tst_agent)
        REQUIRE(!rig.runner->runs("c4"));
    }

    // A hypervisor that picks another MAC fails the entry (the VM is kept, as its own, so it can be deleted); the
    // first failure stops the rest.
    void failuresStopTheRest()
    {
        Rig rig;
        rig.fusion->mac = "00:50:56:3f:00:01";
        auto r = rig.run("c1", { createEntry("lab01"), createEntry("lab02", "fusion", "00:50:56:00:00:02") });
        UPDRAFT_COMPARE(r[0], std::string("failed"));
        UPDRAFT_COMPARE(r[1], std::string("mac"));
        UPDRAFT_COMPARE(r[2], std::string("fusion gave it 00:50:56:3f:00:01, not 00:50:56:00:12:34"));
        UPDRAFT_COMPARE(rig.fusion->calls, (std::vector<std::string>{ "create lab01" }));
        UPDRAFT_TRY(base::Text::contains(rig.output["c1"], "lab02: skipped\n"), 5000);
        UPDRAFT_TRY(rig.runner->owned().size() == 1, 5000);
        rig.utm->createCode = "automation";
        r = rig.run("c2", { createEntry("lab03", "utm", "52:54:00:00:00:03") });
        UPDRAFT_COMPARE(r[1], std::string("automation"));
    }

    static VmEntry copyEntry(const std::string& name, const std::string& of,
                             const std::string& mac = "00:50:56:00:00:21")
    {
        VmEntry e = createEntry(name, "fusion", mac);
        e.spec.reset();
        e.copyOf = of;
        return e;
    }

    void copiesAreValidCommands()
    {
        for (const std::string& h : Vms::hypervisors())
        {
            Vms all = Vms::copies("lab01", h, { "lab02", "lab03", "lab04" }, "lab", false), back;
            std::string why;
            REQUIRE_MESSAGE(Vms::read(Vms::toJson(all), &back, &why),
                            (h + ": " + why)); // two of the same MAC would be refused

            for (const VmEntry& e : back.vms)
            {
                REQUIRE((e.copyOf == "lab01" && e.boot == "disk" && !e.start && Vms::validMac(h, e.mac)));
            }
        }

        UPDRAFT_COMPARE(Vms::reason("source-on"), Vms::copyReason("source-on"));
        UPDRAFT_COMPARE(Vms::reason("snapshots-off"), Vms::snapshotReason("snapshots-off"));
        UPDRAFT_COMPARE(Vms::reason("no-such-code"), std::string());
    }

    // A copy goes by the record: the original's id is what the host gets, and the copy is the agent's own like any other.
    void copiesItsOwn()
    {
        const auto host = std::make_shared<SnapshotHost>();
        host->state = VmPower::Stopped;
        const std::string saved =
            R"([{"name":"lab01","hypervisor":"fusion","id":"F1","last":"stopped","boot_disk":true},{"name":"lab02","hypervisor":"utm","id":"U1"}])";
        Rig rig(gate(), true, saved, host);
        UPDRAFT_COMPARE(rig.runner->refusal({ { copyEntry("lab03", "nobody") } }), std::string("no-source"));
        UPDRAFT_COMPARE(rig.runner->refusal({ { copyEntry("lab03", "lab02") } }), std::string("source-hypervisor"));
        UPDRAFT_COMPARE(rig.runner->refusal({ { copyEntry("lab02", "lab01") } }), std::string("exists"));
        UPDRAFT_COMPARE(
            rig.runner->refusal({ { copyEntry("lab03", "lab01"), copyEntry("lab04", "lab01", "00:50:56:00:00:22") } }),
            std::string("limit"));
        UPDRAFT_COMPARE(rig.run("c1", { copyEntry("lab03", "lab01") })[0], std::string("applied"));
        REQUIRE(host->made.size() == 1);
        UPDRAFT_COMPARE(host->made[0].sourceId, std::string("F1"));
        REQUIRE(host->made[0].sourceHasBootDisk);
        REQUIRE((host->made[0].bootDisk.empty() && host->made[0].templateRef.empty()));
        REQUIRE(base::Text::contains(rig.output["c1"],
                                     "lab03: created on fusion (copy of lab01), 00:50:56:00:00:21 on lab\n"));
        UPDRAFT_TRY(rig.runner->owned().size() == 3, 5000);

        const auto back = VmRunner::registryFrom(rig.registry);
        for (const OwnedVm& v : back)
        {
            UPDRAFT_COMPARE(v.bootDisk, v.name == "lab01"); // the copy has none
        }
    }

    // Stopped and copied in one command: whether it is off is looked at when its turn comes.
    void copiesWhatItJustStopped()
    {
        const auto host = std::make_shared<SnapshotHost>();
        Rig rig(gate(), true, owned(), host);
        UPDRAFT_COMPARE(rig.run("c1", { copyEntry("lab03", "lab01") })[1], std::string("source-on"));
        UPDRAFT_COMPARE(rig.run("c2", { named(VmEntry::Op::Stop, "lab01"), copyEntry("lab03", "lab01") })[0],
                        std::string("applied"));
    }

    void copyChecksCopyNothing()
    {
        constexpr std::int64_t gib = SnapshotHost::kGib;
        const std::vector<std::pair<std::string, std::function<void(SnapshotHost&)>>> cases =
        {
            {
                "source-on",
                [](SnapshotHost& h)
                {
                    h.state = VmPower::Running;
                }
            },
            {
                "source-on",
                [](SnapshotHost& h)
                {
                    h.state = VmPower::Suspended;
                }
            },
            {
                "source-state",
                [](SnapshotHost& h)
                {
                    h.state = VmPower::Unknown;
                }
            },
            {
                "disk-space",
                [](SnapshotHost& h)
                {
                    h.files->files["a.vmdk"] = 100 * gib;
                }
            },
            {
                "source-disk",
                [](SnapshotHost& h)
                {
                    h.disk = 129 * gib;
                }
            },
        };

        for (const auto& [code, setUp] : cases)
        {
            const auto host = std::make_shared<SnapshotHost>();
            host->state = VmPower::Stopped;
            setUp(*host);
            Rig rig(gate(), true, owned(), host);
            const auto r = rig.run("c1", { copyEntry("lab03", "lab01") });
            REQUIRE_MESSAGE(r[1] == code, (code + ": " + r[1] + " " + r[2]));
            REQUIRE_MESSAGE(host->calls.empty(), code);
            REQUIRE(!fleet::Vms::copyReason(code).empty());
            UPDRAFT_COMPARE(rig.runner->owned().size(), std::size_t(2));
        }
    }

    // Nothing stays of a copy that failed, unless the hypervisor is still at it or will not delete it.
    void aFailedCopyLeavesNothing()
    {
        const auto make = []
        {
            const auto host = std::make_shared<SnapshotHost>();
            host->state = VmPower::Stopped;
            host->mac = "00:50:56:00:00:99";
            return host;
        };

        {
            const auto host = make();
            Rig rig(gate(), true, owned(), host);
            UPDRAFT_COMPARE(rig.run("c1", { copyEntry("lab03", "lab01") })[1], std::string("mac"));
            UPDRAFT_COMPARE(host->calls.back(), std::string("delete id-lab03"));
            UPDRAFT_COMPARE(rig.runner->owned().size(), std::size_t(2));
        }

        {
            const auto host = make();
            host->removeError = "it is locked";
            Rig rig(gate(), true, owned(), host);
            REQUIRE(base::Text::contains(rig.run("c1", { copyEntry("lab03", "lab01") })[2],
                                         "what was copied is still there: it is locked"));
            UPDRAFT_TRY(rig.runner->owned().size() == 3, 5000);
        }

        const auto host = make();
        host->unfinished = true;
        Rig rig(gate(), true, owned(), host);
        rig.run("c1", { copyEntry("lab03", "lab01") });
        UPDRAFT_COMPARE(host->calls, (std::vector<std::string>{ "create lab03" }));
        UPDRAFT_TRY(rig.runner->owned().size() == 3, 5000);
    }

    // The boot disk Fusion copied under another name goes; the original's own files are not touched.
    void fusionCopies()
    {
        test::TempDir dir;
        std::vector<std::vector<std::string>> calls;
        const std::string from = FusionHost::vmxPath(dir.path(), "lab01"),
                          to = FusionHost::vmxPath(dir.path(), "lab02");
        const auto folder = [](const std::string& vmx)
        {
            return base::Fs::utf8(base::Fs::path(vmx).parent_path());
        };

        REQUIRE(base::Fs::makeDirs(folder(from)));
        int code = 0;
        FusionHost host(
            "/f/vmcli", "/f/vmrun",
            [&](const std::string&, const std::vector<std::string>& a)
            {
                calls.push_back(a);
                base::Process::Outcome o = ok();

                if (a.size() > 2 && a[2] == "clone")
                {
                    REQUIRE(base::Fs::writeFileAtomic(
                        to,
                        "sata0:0.fileName = \"updraft-boot-cl1.vmdk\"\nethernet0.address = \"00:50:56:00:00:21\"\n"));

                    for (const char* file : { "updraft-boot-cl1.vmdk", "updraft-boot-cl1-flat.vmdk", "lab01-cl1.vmdk" })
                    {
                        REQUIRE(base::Fs::writeFileAtomic(folder(to) + "/" + file, "x"));
                    }

                    o.exitCode = code;

                    if (code)
                    {
                        o.output = "Error: cannot read " + from;
                    }
                }

                return o;
            });

        VmCreate c
        {
            copyEntry("lab02", "lab01"),
            dir.path(),
            {},
            {},
            {
                "nat",
                ""
            }
        };

        c.sourceId = from;
        const VmCreated made = host.create(c);
        REQUIRE_MESSAGE(made.code.empty(), made.error);
        UPDRAFT_COMPARE(calls[0],
                        (std::vector<std::string>{ "-T", "fusion", "clone", from, to, "full", "-cloneName=lab02" }));
        UPDRAFT_COMPARE(calls[1],
                        (std::vector<std::string>{ to, "ConfigParams", "SetEntry", "sata0:0.present", "FALSE" }));
        REQUIRE((!base::Fs::existsAny(folder(to) + "/updraft-boot-cl1.vmdk") &&
                 !base::Fs::existsAny(folder(to) + "/updraft-boot-cl1-flat.vmdk")));
        REQUIRE(base::Fs::existsAny(folder(to) + "/lab01-cl1.vmdk"));
        // one that failed can be tried again, and says no path
        REQUIRE(base::Fs::removeTree(folder(to)));
        code = 255;
        const VmCreated failed = host.create(c);
        REQUIRE((failed.id.empty() && !base::Fs::existsAny(folder(to))));
        REQUIRE_MESSAGE(!base::Text::contains(failed.error, dir.path()), failed.error);

        constexpr std::int64_t gib = SnapshotHost::kGib;
        UPDRAFT_COMPARE(
            FusionHost::capacityFrom("x\nRW 8388608 SPARSE \"a-s001.vmdk\"\nRW 8388608 SPARSE \"a-s002.vmdk\"\n"),
            8 * gib);

        for (const char* bad :
        {
            "", "RW", "RW x SPARSE", "RW -5 SPARSE \"a\"", "RW 99999999999999999999 SPARSE \"a\"",
            "RW 9999999999999999 SPARSE \"a\""
        })
        {
            REQUIRE_MESSAGE(FusionHost::capacityFrom(bad) == -1, bad);
        }

        REQUIRE(base::Fs::writeFileAtomic(from, "nvme0:0.fileName = \"lab01.vmdk\"\n"));
        REQUIRE(base::Fs::writeFileAtomic(folder(from) + "/lab01.vmdk",
                                          std::string(512, 'K') + "\nRW 8388608 SPARSE \"lab01.vmdk\"\n"));
        const VmSource size = host.source(from);
        UPDRAFT_COMPARE(size.diskBytes, 4 * gib);
        REQUIRE((size.copyBytes > 0 && size.freeBytes > 0));
    }

    void utmCopies()
    {
        std::vector<std::string> args;
        base::Process::Outcome next = ok("A1B2-C4 52:54:00:00:00:22\n");
        UtmHost host(
            [&](const std::string&, const std::vector<std::string>& a)
            {
                args = a;
                return next;
            });
        VmEntry e = copyEntry("lab03", "lab02", "52:54:00:00:00:22");
        e.hypervisor = "utm";

        VmCreate c
        {
            e,
            "/d",
            {},
            {},
            {
                "",
                "shared"
            }
        };

        c.sourceId = "A1B2-C3";
        c.sourceHasBootDisk = true;
        UPDRAFT_COMPARE(host.create(c).id, std::string("A1B2-C4"));
        UPDRAFT_COMPARE(
            std::vector<std::string>(args.end() - 8, args.end()),
            (std::vector<std::string>{ "", "lab03", "shared", "", "52:54:00:00:00:22", "", "A1B2-C3", "yes" }));

        const std::vector<std::pair<std::string, VmPower>> states =
        {
            {
                "stopped 900",
                VmPower::Stopped
            },
            {
                "started 1",
                VmPower::Running
            },
            {
                "paused 1",
                VmPower::Suspended
            },
            {
                "other 1",
                VmPower::Unknown
            },
            {
                "",
                VmPower::Unknown
            }
        };

        for (const auto& [said, power] : states)
        {
            next = ok(said + "\n");
            REQUIRE_MESSAGE((host.power("A1B2-C3") == power), said);
        }

        next = ok("stopped 900\n");
        UPDRAFT_COMPARE(host.source("A1B2-C3").diskBytes, std::int64_t(-1)); // UTM does not say
        UPDRAFT_COMPARE(host.source("A1B2-C3").copyBytes, std::int64_t(900) << 20);

        for (const char* bad : { "stopped", "stopped x", "stopped -1", "stopped 5 5", "stopped 99999999999999" })
        {
            next = ok(bad);
            REQUIRE_MESSAGE(host.source("A1B2-C3").copyBytes == -1, bad);
        }
    }

    // UTM calls a VM it saved to disk stopped, so the agent goes by what it did last.
    void aSuspendedUtmVmIsNotCopied()
    {
        const auto host = std::make_shared<SnapshotHost>();
        host->state = VmPower::Stopped;
        test::TempDir dir;
        VmRunner::Options o;
        o.config = gate();
        o.config.dir = dir.path();

        o.hosts =
        {
            {
                "utm",
                host
            }
        };

        VmRunner::Host h;
        std::string code;
        h.result = [&](const std::string&, const std::string&, const std::string& c, const std::string&)
        {
            code = c;
        };

        VmRunner runner(test::TestLoop::loop(), std::move(o), std::move(h),
                        R"([{"name":"lab01","hypervisor":"utm","id":"U1","last":"suspended"}])");
        VmEntry e = copyEntry("lab03", "lab01", "52:54:00:00:00:22");
        e.hypervisor = "utm";
        REQUIRE(runner.start("c1", { { e } }));
        UPDRAFT_TRY(!code.empty(), 5000);
        UPDRAFT_COMPARE(code, std::string("source-on"));
    }

    // Fusion: vmcli makes the VM and its disk, the entries go in one by one, vmrun starts it; the MAC is read back
    // from the .vmx file.
    void fusionArguments()
    {
        test::TempDir dir;
        std::vector<std::vector<std::string>> calls;
        const std::string vmx = FusionHost::vmxPath(dir.path(), "lab01");
        FusionHost host("/f/vmcli", "/f/vmrun",
                        [&](const std::string& program, const std::vector<std::string>& args)
                        {
                            std::vector<std::string> call = { program };
                            call.insert(call.end(), args.begin(), args.end());
                            calls.push_back(call);

                            if (args.size() > 5 && args[0] == "VM" && args[1] == "Create")
                            { // like vmcli: NAME.vmx in the -d folder
                                base::Fs::makeDirs(args[5]);
                                base::Fs::writeFileAtomic(base::Fs::utf8(base::Fs::path(args[5]) / (args[3] + ".vmx")),
                                                          "displayName = \"lab01\"\n");
                            }

                            if (args.size() == 5 && args[3] == "ethernet0.address")
                            {
                                base::Fs::writeFileAtomic(vmx, base::Fs::readFile(vmx, 1 << 20).value_or("") +
                                                                   "ethernet0.address = \"00:50:56:00:12:34\"\n");
                            }

                            return ok();
                        });
        const std::string boot = dir.filePath("boot.img");
        base::Fs::writeFileAtomic(boot, std::string(4096, 'x'));

        VmCreate c
        {
            createEntry("lab01"),
            dir.path(),
            {},
            boot,
            {
                "vmnet1",
                ""
            }
        };

        const VmCreated made = host.create(c);
        REQUIRE_MESSAGE(made.code.empty(), made.error);
        UPDRAFT_COMPARE(made.id, vmx);
        UPDRAFT_COMPARE(made.mac, std::string("00:50:56:00:12:34"));
        using V = std::vector<std::string>;
        UPDRAFT_COMPARE(calls[0], (V
        {
            "/f/vmcli", "VM", "Create", "-n", "lab01", "-d", base::Fs::utf8(base::Fs::path(vmx).parent_path()), "-c",
            "arm-debian12-64"
        }));
        UPDRAFT_COMPARE(calls[1], (V
        {
            "/f/vmcli", vmx, "Disk", "Create", "-f", base::Fs::utf8(base::Fs::path(vmx).parent_path() / "lab01.vmdk"),
            "-a", "lsilogic", "-s", "20GB", "-t", "0"
        }));
        std::vector<std::string> entries;

        for (std::size_t i = 2; i < calls.size(); ++i)
        {
            entries.push_back(calls[i][4] + "=" + calls[i][5]);
        }

        UPDRAFT_COMPARE(entries,
                        (V
                        {
                            "memsize=2048", "numvcpus=2", "firmware=efi", "nvme0.present=TRUE", "nvme0:0.present=TRUE",
                            "nvme0:0.fileName=lab01.vmdk", "ethernet0.present=TRUE", "ethernet0.virtualDev=e1000e",
                            "ethernet0.connectionType=custom", "ethernet0.vnet=vmnet1", "ethernet0.addressType=static",
                            "ethernet0.address=00:50:56:00:12:34", "sata0.present=TRUE", "sata0:0.present=TRUE",
                            "sata0:0.fileName=updraft-boot.vmdk"
                        }));
        const std::string descriptor =
            base::Fs::readFile(base::Fs::utf8(base::Fs::path(vmx).parent_path() / "updraft-boot.vmdk"), 4096)
                .value_or("");
        REQUIRE(base::Text::contains(descriptor, "RW 8 FLAT \"updraft-boot.img\" 0\n"));
        REQUIRE(base::Text::contains(descriptor, "createType=\"monolithicFlat\""));
        UPDRAFT_COMPARE(host.create(c).code, std::string("exists")); // never over a VM that is already there
        calls.clear();
        REQUIRE(host.start(vmx).empty());
        REQUIRE(host.suspend(vmx).empty());
        REQUIRE(host.resume(vmx).empty());
        REQUIRE(host.remove(vmx).empty());
        REQUIRE(!base::Fs::existsAny(base::Fs::utf8(base::Fs::path(vmx).parent_path()))); // the bundle it made goes too
        UPDRAFT_COMPARE(calls, (std::vector<V>
        {
            { "/f/vmrun", "-T", "fusion", "start", vmx, "nogui" },
            { "/f/vmrun", "-T", "fusion", "suspend", vmx, "hard" },
            { "/f/vmrun", "-T", "fusion", "start", vmx, "nogui" },
            { "/f/vmrun", "-T", "fusion", "stop", vmx, "hard" },
            { "/f/vmrun", "-T", "fusion", "deleteVM", vmx }
        }));
        auto t = createEntry("lab02");
        t.spec.reset();
        t.templateName = "debian-base";
        calls.clear();
        host.create({ t, dir.path(), "/vms/base.vmx", {}, { "nat", "" } });
        UPDRAFT_COMPARE(calls[0], (V
        {
            "/f/vmrun", "-T", "fusion", "clone", "/vms/base.vmx", FusionHost::vmxPath(dir.path(), "lab02"), "full",
            "-cloneName=lab02"
        }));
        UPDRAFT_COMPARE(FusionHost::guestType({ "amd64", 1, 512, 4, "rhel" }), std::string("rhel9-64"));
        UPDRAFT_COMPARE(FusionHost::guestType({ "arm64", 4, 4096, 64, "windows" }), std::string("arm-windows11-64"));
        auto win = createEntry("win01");
        win.spec = fleet::VmSpec{ "arm64", 4, 4096, 64, "windows" };
        std::vector<std::string> winEntries;

        for (const auto& [k, v] : FusionHost::entries({ win, dir.path(), {}, boot, { "vmnet8", "" } }, true))
        {
            winEntries.push_back(k + "=" + v);
        }

        // iPXE and wimboot are unsigned, and Windows on arm64 has a driver for vmxnet3 only
        REQUIRE(std::count(winEntries.begin(), winEntries.end(), "uefi.secureBoot.enabled=FALSE") == 1);
        REQUIRE(std::count(winEntries.begin(), winEntries.end(), "ethernet0.virtualDev=vmxnet3") == 1);
        UPDRAFT_COMPARE(
            FusionHost::macFrom("ethernet0.addressType = \"static\"\nethernet0.address = \"00:50:56:0A:BB:CC\"\n"),
            std::string("00:50:56:0a:bb:cc"));
    }

    // UTM: fixed scripts, every value an argument after them (never inside the script), the id and MAC read back,
    // and macOS's automation refusal named for what it is.
    void utmArguments()
    {
        std::vector<std::string> args;
        base::Process::Outcome next = ok("A1B2-C3 52:54:00:00:00:02\n");
        UtmHost host(
            [&](const std::string& program, const std::vector<std::string>& a)
            {
                UPDRAFT_COMPARE(program, std::string("/usr/bin/osascript"));
                args = a;
                return next;
            });
        auto e = createEntry("lab02", "utm", "52:54:00:00:00:02");
        e.spec->memoryMib = 4096;
        const VmCreated made = host.create({ e, "/d", {}, "/d/lab02-boot.img", { "", "bridged:en0" } });
        UPDRAFT_COMPARE(made.id, std::string("A1B2-C3"));
        UPDRAFT_COMPARE(made.mac, std::string("52:54:00:00:00:02"));
        const std::vector<std::string> values(args.end() - 11, args.end());
        UPDRAFT_COMPARE(values, (std::vector<std::string>
        {
            "lab02", "aarch64", "4096", "2", "20480", "bridged", "en0", "52:54:00:00:00:02", "/d/lab02-boot.img",
            "debian", ""
        }));

        for (std::size_t i = 0; i + 11 < args.size(); i += 2)
        {
            UPDRAFT_COMPARE(args[i], std::string("-e"));
            REQUIRE(!base::Text::contains(args[i + 1], "lab02")); // the script never holds a value
        }

        REQUIRE(base::Text::contains(base::Text::join(args, "\n"),
                                     "make new virtual machine with properties {backend:qemu"));
        REQUIRE(base::Text::contains(base::Text::join(args, "\n"),
                                     "interface:NVMe")); // Windows Setup's only choice on arm64
        REQUIRE(base::Text::contains(base::Text::join(args, "\n"),
                                     "virtio-ramfb")); // a VM made by script has no display otherwise
        next.exitCode = 1;
        next.errorOutput = "execution error: Not authorized to send Apple events to UTM. (-1743)";
        const VmCreated denied = host.create({ e, "/d", {}, {}, { "", "shared" } });
        UPDRAFT_COMPARE(denied.code, std::string("automation"));
        REQUIRE(!host.start("A1B2-C3").empty());
        next = ok();
        REQUIRE(host.remove("A1B2-C3").empty());
        UPDRAFT_COMPARE(args.back(), std::string("A1B2-C3"));
        REQUIRE(base::Text::contains(base::Text::join(args, "\n"), "delete vm"));
        REQUIRE(host.suspend("A1B2-C3").empty());
        UPDRAFT_COMPARE(args, (std::vector<std::string>
        {
            "-e", "on run argv", "-e",
            "tell application \"UTM\" to suspend virtual machine id (item 1 of argv) with saving", "-e", "end run",
            "A1B2-C3"
        }));
        REQUIRE(host.resume("A1B2-C3").empty()); // UTM's start resumes a suspended VM
        REQUIRE(base::Text::contains(base::Text::join(args, "\n"), "to start virtual machine id (item 1 of argv)"));
        UPDRAFT_COMPARE(UtmHost::networkValues({ "", "host" }), (std::pair<std::string, std::string>{ "host", "" }));
    }

    static std::string owned(const std::string& snapshots = {})
    {
        return R"([{"name":"lab01","hypervisor":"fusion","id":"F1","last":"started")" +
               (snapshots.empty() ? std::string() : R"(,"snapshots":)" + snapshots) +
               R"(},{"name":"lab02","hypervisor":"utm","id":"U1"}])";
    }

    // Refused before anything runs: VMs that are not its own, UTM, the owner's switch and hypervisor list.
    void snapshotGate()
    {
        using Op = VmEntry::Op;
        const auto host = std::make_shared<SnapshotHost>();

        Rig rig(gate(), true, owned(), host);
        for (Op op : { Op::Snapshot, Op::Revert, Op::DeleteSnapshot })
        {
            UPDRAFT_COMPARE(rig.runner->refusal({ { shot(op, "lab01", "s1") } }), std::string());
            UPDRAFT_COMPARE(rig.runner->refusal({ { shot(op, "someone-elses", "s1") } }), std::string("not-ours"));
            UPDRAFT_COMPARE(rig.runner->refusal({ { shot(op, "lab01", "s1"), shot(op, "lab02", "s1") } }),
                            std::string("snapshots-unsupported"));
        }

        REQUIRE(!UtmHost({}).snapshotsUnsupported().empty());
        AgentConfig::Vms off = gate();
        off.maxSnapshots = 0;
        UPDRAFT_COMPARE(Rig(off, true, owned(), host).runner->refusal({ { shot(Op::Revert, "lab01", "s1") } }),
                        std::string("snapshots-off"));
        AgentConfig::Vms utmOnly = gate();
        utmOnly.hypervisors = { "utm" };
        UPDRAFT_COMPARE(Rig(utmOnly, true, owned(), host).runner->refusal({ { shot(Op::Snapshot, "lab01", "s1") } }),
                        std::string("hypervisor-off"));
        REQUIRE(host->calls.empty());
    }

    // Take, go back, delete: what is said, what is recorded, and that a running VM is powered off before a revert.
    void snapshotsRevertsAndDeletes()
    {
        using Op = VmEntry::Op;
        using V = std::vector<std::string>;
        const auto host = std::make_shared<SnapshotHost>();
        host->names = { "by hand; rm -rf" }; // someone's own: counted, never named
        Rig rig(gate(), true, owned(), host);
        REQUIRE(!rig.runner->owned()[0].snapshots); // a record from before: not known
        UPDRAFT_COMPARE(rig.run("c1", { shot(Op::Snapshot, "lab01", "s1") })[0], std::string("applied"));
        UPDRAFT_COMPARE(rig.output["c1"],
                        std::string("lab01: snapshot s1 taken (with its memory, 2.00 GiB); the VM is running\n"));
        const auto vm = [&]
        {
            return *std::find_if(rig.runner->owned().begin(), rig.runner->owned().end(),
                                 [](const OwnedVm& v)
                                 {
                                     return v.name == "lab01";
                                 });
        };

        REQUIRE(vm().snapshots);
        UPDRAFT_COMPARE(vm().snapshots->total, 2);
        UPDRAFT_COMPARE(vm().snapshots->taken.size(), std::size_t(1));
        REQUIRE(vm().snapshots->taken[0].memory == VmSnapshot::Memory::With);
        REQUIRE(base::Time::parseIso(vm().snapshots->taken[0].time));
        UPDRAFT_COMPARE(vm().lastOp, std::string("started")); // a snapshot does not start or stop it
        REQUIRE(!base::Text::contains(rig.registry, "by hand"));
        host->calls.clear();
        host->stopLag = 2;
        UPDRAFT_COMPARE(rig.run("c2", { shot(Op::Revert, "lab01", "s1") })[0], std::string("applied"));
        UPDRAFT_COMPARE(host->calls, (V{ "stop F1", "revert F1 s1" })); // and it is not started again
        UPDRAFT_COMPARE(
            rig.output["c2"],
            std::string("lab01: reverted to s1 (powered off first): everything since is gone; the VM is suspended\n"));
        UPDRAFT_COMPARE(vm().lastOp, std::string("reverted"));
        host->calls.clear();
        UPDRAFT_COMPARE(rig.run("c3", { shot(Op::DeleteSnapshot, "lab01", "s1") })[0], std::string("applied"));
        UPDRAFT_COMPARE(host->calls, (V{ "drop F1 s1" }));
        REQUIRE(base::Text::contains(rig.output["c3"], "snapshot s1 deleted, 1 other(s) kept"));
        UPDRAFT_COMPARE(vm().snapshots->total, 1);
        REQUIRE(vm().snapshots->taken.empty());
        // a VM that is off has no memory to save, and no .vmem is not taken for one
        host->state = VmPower::Stopped;
        rig.run("c4", { shot(Op::Snapshot, "lab01", "s2") });
        REQUIRE(base::Text::contains(rig.output["c4"], "disk only, the VM was off"));
        // the record survives a restart
        Rig again(gate(), true, rig.registry, host);
        const auto& back = again.runner->owned();
        const auto it = std::find_if(back.begin(), back.end(),
                                     [](const OwnedVm& v)
                                     {
                                         return v.name == "lab01";
                                     });
        REQUIRE((it != back.end() && it->snapshots && it->snapshots->taken.size() == 1 &&
                 it->snapshots->taken[0].memory == VmSnapshot::Memory::Without));
    }

    // Everything a check stops changes nothing on any VM of the command.
    void snapshotChecksChangeNothing()
    {
        using Op = VmEntry::Op;

        struct Case
        {
            std::string what, code;
            Op op;
            std::function<void(SnapshotHost&, AgentConfig::Vms&)> setUp;
        };

        constexpr std::int64_t gib = SnapshotHost::kGib;
        const std::vector<Case> cases =
        {
            {
                "name taken",
                "snapshot-exists",
                Op::Snapshot,
                [](SnapshotHost& h, AgentConfig::Vms&)
                {
                    h.names = { "s1" };
                }
            },
            {
                "too many, by hand too",
                "snapshot-limit",
                Op::Snapshot,
                [](SnapshotHost& h, AgentConfig::Vms&)
                {
                    h.names = { "a", "B c", "d" };
                }
            },
            {
                "snapshot space",
                "snapshot-limit",
                Op::Snapshot,
                [](SnapshotHost& h, AgentConfig::Vms&)
                {
                    h.files->snapshotBytes = 31 * gib;
                }
            },
            {
                "the VM's disk limit",
                "snapshot-limit",
                Op::Snapshot,
                [](SnapshotHost& h, AgentConfig::Vms&)
                {
                    h.files->files["a.vmdk"] = 127 * gib;
                }
            },
            {
                "unknown memory counts as the owner's most",
                "snapshot-limit",
                Op::Snapshot,
                [](SnapshotHost& h, AgentConfig::Vms& c)
                {
                    h.files->memoryBytes = 0;
                    c.maxSnapshotGib = 4;
                }
            },
            {
                "free space",
                "disk-space",
                Op::Snapshot,
                [](SnapshotHost& h, AgentConfig::Vms&)
                {
                    h.files->freeBytes = 2 * gib;
                }
            },
            {
                "free space not known",
                "vm-state",
                Op::Snapshot,
                [](SnapshotHost& h, AgentConfig::Vms&)
                {
                    h.files->freeBytes = -1;
                }
            },
            {
                "files not readable",
                "vm-state",
                Op::Snapshot,
                [](SnapshotHost& h, AgentConfig::Vms&)
                {
                    h.files.reset();
                }
            },
            {
                "list not readable",
                "vm-state",
                Op::Revert,
                [](SnapshotHost& h, AgentConfig::Vms&)
                {
                    h.names = { "s1" };
                    h.listReadable = false;
                }
            },
            {
                "state not known",
                "vm-state",
                Op::Revert,
                [](SnapshotHost& h, AgentConfig::Vms&)
                {
                    h.names = { "s1" };
                    h.state = VmPower::Unknown;
                }
            },
            {
                "missing",
                "no-snapshot",
                Op::Revert,
                [](SnapshotHost& h, AgentConfig::Vms&)
                {
                    h.names = { "s11" };
                }
            },
            {
                "twice",
                "snapshot-ambiguous",
                Op::Revert,
                [](SnapshotHost& h, AgentConfig::Vms&)
                {
                    h.names = { "s1", "s1" };
                }
            },
            {
                "no room to go back",
                "disk-space",
                Op::Revert,
                [](SnapshotHost& h, AgentConfig::Vms&)
                {
                    h.names = { "s1" };
                    h.files->freeBytes = 2 * gib;
                }
            },
            {
                "running",
                "vm-running",
                Op::DeleteSnapshot,
                [](SnapshotHost& h, AgentConfig::Vms&)
                {
                    h.names = { "s1" };
                }
            },
            {
                "missing to delete",
                "no-snapshot",
                Op::DeleteSnapshot,
                [](SnapshotHost& h, AgentConfig::Vms&)
                {
                    h.state = VmPower::Stopped;
                }
            },
            {
                "no room to merge",
                "disk-space",
                Op::DeleteSnapshot,
                [](SnapshotHost& h, AgentConfig::Vms&)
                {
                    h.names = { "s1" };
                    h.state = VmPower::Stopped;
                    h.files->largestDelta = 200 * gib;
                }
            },
        };

        for (const Case& c : cases)
        {
            const auto host = std::make_shared<SnapshotHost>();
            AgentConfig::Vms config = gate();
            c.setUp(*host, config);
            Rig rig(config, true, owned(R"({"total":1,"taken":[{"name":"s9","time":"2026-12-21T10:00:00Z"}]})"), host);
            const auto r = rig.run("c1", { named(VmEntry::Op::Stop, "lab02"), shot(c.op, "lab01", "s1") });
            const std::string got = c.what + ": " + r[1] + " " + r[2];
            REQUIRE_MESSAGE(r[1] == c.code, got);
            REQUIRE_MESSAGE(host->calls.empty(), c.what);
            REQUIRE_MESSAGE(rig.utm->calls.empty(), c.what); // the entry before it did not run either
            REQUIRE(base::Text::contains(rig.output["c1"], "lab01: " + c.code + ": "));
            REQUIRE(base::Text::contains(rig.output["c1"], "nothing in this command was done"));
            REQUIRE(!fleet::Vms::snapshotReason(c.code).empty());
        }
    }

    // A failure half way says what state the VM was left in, and the record does not claim more than is known.
    void snapshotFailuresSayWhatWasLeft()
    {
        using Op = VmEntry::Op;
        const auto run = [](const std::shared_ptr<SnapshotHost>& host, Op op, OwnedVm* after)
        {
            Rig rig(gate(), true, owned(), host);
            const auto r = rig.run("c1", { shot(op, "lab01", "s1") });
            UPDRAFT_COMPARE(r[0] + " " + r[1], std::string("failed tool"));
            REQUIRE(base::Text::contains(rig.output["c1"],
                                         r[2])); // the reason reaches the server, not only the agent's log

            for (const OwnedVm& v : rig.runner->owned())
            {
                if (v.name == "lab01")
                {
                    *after = v;
                }
            }

            return r[2];
        };

        const auto has = [](const std::string& text, const std::string& part)
        {
            REQUIRE_MESSAGE(base::Text::contains(text, part), text);
        };

        OwnedVm after;
        auto host = std::make_shared<SnapshotHost>();
        host->takeError = "vmrun snapshot: timed out";
        std::string said = run(host, Op::Snapshot, &after);
        has(said, "timed out; the VM is now running, and no snapshot s1 is listed, perhaps not whole");
        UPDRAFT_COMPARE(after.lastOp, std::string("started"));
        host = std::make_shared<SnapshotHost>();
        host->takeListsNothing = true; // "done", but nothing to show for it: never a success
        has(run(host, Op::Snapshot, &after), "does not list it");

        host = std::make_shared<SnapshotHost>();
        host->names = { "s1" };
        host->stopWorks = false;
        has(run(host, Op::Revert, &after),
            "could not be powered off (exit 255), so it was not reverted; the VM is now running");
        UPDRAFT_COMPARE(host->calls, (std::vector<std::string>{ "stop F1" }));
        UPDRAFT_COMPARE(after.lastOp, std::string());

        host = std::make_shared<SnapshotHost>();
        host->names = { "s1" };
        host->revertError = "vmrun revertToSnapshot: exit 255";
        said = run(host, Op::Revert, &after);
        has(said,
            "it was powered off first, then the revert failed: vmrun revertToSnapshot: exit 255; the VM is now stopped, and the snapshot s1 is listed");
        has(said, "may or may not have gone back");
        UPDRAFT_COMPARE(after.lastOp, std::string("stopped"));
        UPDRAFT_COMPARE(after.snapshots->total, 1);

        host = std::make_shared<SnapshotHost>();
        host->names = { "s1", "s2" };
        host->state = VmPower::Stopped;
        host->dropError = "vmrun deleteSnapshot: exit 255";
        has(run(host, Op::DeleteSnapshot, &after), "the VM is now stopped, and the snapshot s1 is listed");
        UPDRAFT_COMPARE(after.snapshots->total, 2);
    }

    // vmrun's exact arguments, the running list and the .vmx for the state, and the files of the VM's own folder.
    void fusionSnapshots()
    {
        using V = std::vector<std::string>;
        test::TempDir dir;
        const std::string vmx = FusionHost::vmxPath(dir.path(), "lab01"),
                          bundle = base::Fs::utf8(base::Fs::path(vmx).parent_path());
        base::Fs::makeDirs(bundle);
        base::Fs::writeFileAtomic(vmx, "memsize = \"2048\"\ncheckpoint.vmState = \"\"\n");
        std::vector<V> calls, slow;
        base::Process::Outcome next = ok();
        const auto into = [&](std::vector<V>& list)
        {
            return [&](const std::string& program, const V& args)
            {
                V call = { program };
                call.insert(call.end(), args.begin(), args.end());
                list.push_back(call);
                return next;
            };
        };

        FusionHost host("/f/vmcli", "/f/vmrun", into(calls), into(slow));
        REQUIRE(host.takeSnapshot(vmx, "s1").empty());
        REQUIRE(host.revertTo(vmx, "s1").empty());
        REQUIRE(host.deleteSnapshot(vmx, "s1").empty());
        UPDRAFT_COMPARE(slow, (std::vector<V>
        {
            { "/f/vmrun", "-T", "fusion", "snapshot", vmx, "s1" },
            { "/f/vmrun", "-T", "fusion", "revertToSnapshot", vmx, "s1" },
            {
                "/f/vmrun", "-T", "fusion", "deleteSnapshot", vmx, "s1"
            }
        })); // never andDeleteChildren
        REQUIRE(calls.empty());
        next = ok("Total snapshots: 2\ns1\nMy own one\n");
        UPDRAFT_COMPARE(*host.snapshots(vmx, nullptr), (V{ "s1", "My own one" }));
        UPDRAFT_COMPARE(calls[0], (V{ "/f/vmrun", "-T", "fusion", "listSnapshots", vmx }));
        next = ok("Total running VMs: 1\n/Users/x/Other.vmwarevm/Other.vmx\n");
        REQUIRE(host.power(vmx) == VmPower::Stopped);
        UPDRAFT_COMPARE(calls[1], (V{ "/f/vmrun", "-T", "fusion", "list" }));
        next = ok("Total running VMs: 2\n/Users/x/Other.vmwarevm/Other.vmx\n" + vmx + "\n");
        REQUIRE(host.power(vmx) == VmPower::Running);
        next = ok("Total running VMs: 2\n/Users/x/Other.vmwarevm/Other.vmx\n"); // cut off
        REQUIRE(host.power(vmx) == VmPower::Unknown);
        next = ok("Total running VMs: 0\n");
        base::Fs::writeFileAtomic(vmx, "memsize = \"2048\"\ncheckpoint.vmState = \"lab01-1234.vmss\"\n");
        REQUIRE(host.power(vmx) == VmPower::Suspended);
        REQUIRE(host.power(vmx + "x") == VmPower::Unknown);
        next.exitCode = 255;
        next.output = "Error: Cannot open VM: " + vmx + ", it is in use\n";
        REQUIRE(host.power(vmx) == VmPower::Unknown);
        std::string why;
        REQUIRE(!host.snapshots(vmx, &why));
        UPDRAFT_COMPARE(why,
                        std::string("vmrun listSnapshots: exit 255 (Error: Cannot open VM: the VM, it is in use)"));
        REQUIRE(!base::Text::contains(host.revertTo(vmx, "s1"), dir.path()));
        REQUIRE(base::Text::contains(
            host.stop(vmx), "Cannot open VM: the VM, it is in use")); // it goes to the server with a failed revert

        const auto put = [&](const std::string& name, std::size_t bytes)
        {
            base::Fs::writeFileAtomic(base::Fs::utf8(base::Fs::path(bundle) / name), std::string(bytes, 'x'));
        };

        put("lab01.vmdk", 1000);
        put("lab01-000001.vmdk", 300);
        put("updraft-boot-000001.vmdk", 40);
        put("lab01-Snapshot1.vmem", 5000);
        put("lab01-Snapshot1.vmsn", 50);
        const auto space = host.space(vmx);
        REQUIRE(space);
        UPDRAFT_COMPARE(space->snapshotBytes, std::int64_t(5390));
        UPDRAFT_COMPARE(space->largestDelta, std::int64_t(300));
        UPDRAFT_COMPARE(space->memoryBytes, std::int64_t(2048) * 1024 * 1024);
        REQUIRE(space->freeBytes > 0);
        REQUIRE(space->total() > 6390);
        REQUIRE(!host.space("/nowhere/x/y.vmx"));
        REQUIRE(!FusionHost::isSnapshotFile("lab-000001", "lab-000001.vmdk")); // the VM's own name
        REQUIRE(FusionHost::isSnapshotFile("lab-000001", "lab-000001-000002.vmdk"));
        REQUIRE(FusionHost::isSnapshotFile("lab01", "lab01-000002-s001.vmdk"));
        REQUIRE(!FusionHost::isSnapshotFile("lab01", "lab01-s001.vmdk"));
        REQUIRE(!FusionHost::isSnapshotFile("lab01", "lab01-1234.vmem")); // a suspended VM's own memory
    }

    // The counted lists vmrun prints: read whole or not at all.
    void listOutputIsReadWholeOrNotAtAll()
    {
        const auto n = [](const std::string& text)
        {
            const auto l = FusionHost::countedLines(text, "Total snapshots");
            return l ? int(l->size()) : -1;
        };

        UPDRAFT_COMPARE(n("Total snapshots: 0\n"), 0);
        UPDRAFT_COMPARE(n("Total snapshots: 0"), 0);
        UPDRAFT_COMPARE(n("Total snapshots: 2\r\na\r\nb\r\n"), 2);
        UPDRAFT_COMPARE(n("Total snapshots: 1\n\n"), 1); // an empty name is still one

        for (const char* bad :
        {
            "", "\n", "Total snapshots:", "Total snapshots: \n", "Total snapshots: x\n", "Total snapshots: -1\n",
            "Total snapshots: 2\na\n", "Total snapshots: 1\na\nb\n", "Total snapshots: 1\n",
            "Total snapshots: 99999999999999999999999\na\n", "Error: no\nTotal snapshots: 0\n", "a\n",
            "Total running VMs: 0\n"
        })
        {
            REQUIRE_MESSAGE(n(bad) == -1, bad);
        }
    }

    // The executor's first result, and the owner's settings as the config reader takes them.
    void executorAndConfig()
    {
        Rig rig;

        class Target : public CommandTarget
        {
        public:
            explicit Target(VmRunner& r)
                : m_r(r)
            {}

            void checkNow() override {}

            void setPaused(bool) override {}

            std::string deferralReason() const override { return {}; }

            std::vector<std::string> productNames() const override { return {}; }

            void acceptLicense(const std::string&, const std::string&) override {}

            bool install(const std::string&, const std::string&) override { return false; }

            bool rollback(const std::string&, const std::string&) override { return false; }

            std::string vmsRefusal(const Vms& v) const override { return m_r.refusal(v); }

            bool startVms(const fleet::Command& c) override { return m_r.start(c.id, c.vms); }

        private:
            VmRunner& m_r;
        } target(*rig.runner);

        CommandExecutor ex(target);
        fleet::Command c;
        c.id = "c-x";
        c.action = fleet::CommandAction::Vm;
        c.vms.vms = { named(VmEntry::Op::Start, "nobody") };
        const auto refused = ex.run(c);
        UPDRAFT_COMPARE(refused.code, std::string("not-ours"));
        c.vms.vms = { createEntry("lab09") };
        UPDRAFT_COMPARE(ex.run(c).code, std::string("started"));
        UPDRAFT_TRY(rig.results.contains("c-x"), 20000);
        std::string err;
        const auto cfg = AgentConfig::fromJson(
            R"({"policy_repo":"a/b","root_certificate":")" UPDRAFT_TEST_ROOT
            R"(","machine_id":"m","platform":"macos-arm64","state_dir":"/s","ipc_name":"i",)"
            R"("vms":{"enabled":true,"hypervisors":["fusion","utm"],"templates":{"debian-base":"/v/b.vmx"},)"
            R"("networks":{"lab":{"fusion":"vmnet1","utm":"bridged:en0"}},"max_vms":4,"max_snapshots":5}})",
            &err);
        REQUIRE_MESSAGE(cfg, err);
        UPDRAFT_COMPARE(cfg->vms.dir, std::string("/s/vms"));
        UPDRAFT_COMPARE(cfg->vms.networks.at("lab").utm, std::string("bridged:en0"));
        UPDRAFT_COMPARE(cfg->vms.maxVms, 4);
        UPDRAFT_COMPARE(cfg->vms.maxSnapshots, 5);
        UPDRAFT_COMPARE(cfg->vms.maxSnapshotGib, 32);

        const std::vector<std::pair<std::string, std::string>> bad =
        {
            {
                R"({"hypervisors":["parallels"]})",
                "vms.hypervisors"
            },
            {
                R"({"dir":"vms"})",
                "vms.dir must be an absolute path"
            },
            {
                R"({"networks":{"lab":{"fusion":"vmnet1; rm"}}})",
                ".fusion must be"
            },
            {
                R"({"networks":{"lab":{"utm":"bridged:en0 x"}}})",
                ".utm must be"
            },
            {
                R"({"networks":{"lab":{"libvirt":"bridge:"}}})",
                ".libvirt must be"
            },
            {
                R"({"networks":{"lab":{"libvirt":"network:default"}}})",
                ".libvirt must be"
            },
            {
                R"({"networks":{"lab":{"hyperv":"Any*"}}})",
                ".hyperv must be"
            },
            {
                R"({"virsh":"virsh"})",
                "vms.virsh"
            },
            {
                R"({"tart":"tart"})",
                "vms.tart"
            },
            {
                R"({"vboxmanage":"VBoxManage"})",
                "vms.tart and vms.vboxmanage"
            },
            {
                R"({"qemu":"bin"})",
                "vms.qemu"
            },
            {
                R"({"networks":{"lab":{"qemu":"bridge:en0"}}})",
                ".qemu must be user"
            },
            {
                R"({"networks":{"lab":{"tart":"bridged:list"}}})",
                ".tart must be"
            },
            {
                R"({"networks":{"lab":{"tart":"softnet"}}})",
                ".tart must be"
            },
            {
                R"({"networks":{"lab":{"virtualbox":"bridged:"}}})",
                ".virtualbox must be"
            },
            {
                R"({"networks":{"lab":{"virtualbox":"generic:x"}}})",
                ".virtualbox must be"
            },
            {
                R"({"powershell":"powershell"})",
                "vms.powershell"
            },
            {
                R"({"max_vms":0})",
                "vms limits"
            },
            {
                R"({"max_snapshots":17})",
                "max_snapshots 0 to 16"
            },
            {
                R"({"max_snapshots":-1})",
                "max_snapshots 0 to 16"
            },
            {
                R"({"max_snapshot_gib":0})",
                "max_snapshot_gib at least 1"
            },
            {
                R"({"templates":{"Bad Name":"/v.vmx"}})",
                "vms.templates"
            },
            {
                R"({"images":{"Bad Name":{"file":"/i.qcow2"}}})",
                "vms.images names"
            },
            {
                R"({"images":{"a":{}}})",
                "vms.images.a needs a file"
            },
            {
                R"({"images":{"a":{"file":"i.qcow2"}}})",
                "absolute"
            },
            {
                R"({"images":{"a":{"file":"/i.qcow2","seed":"s"}}})",
                "absolute"
            },
            {
                R"({"images":{"a":{"file":"/i.img"}}})",
                "vms.images.a.format"
            },
            {
                R"({"images":{"a":{"file":"/i.img","format":"iso"}}})",
                "vms.images.a.format"
            },
            {
                R"({"images":{"a":{"proxmox":"local:iso/a.raw"}}})",
                "vms.images.a.proxmox"
            },
        };

        for (const auto& [vms, expect] : bad)
        {
            REQUIRE_MESSAGE(
                !AgentConfig::fromJson(
                    R"({"policy_repo":"a/b","root_certificate":")" UPDRAFT_TEST_ROOT
                    R"(","machine_id":"m","platform":"macos-arm64","state_dir":"/s","ipc_name":"i","vms":)" +
                        vms + "}",
                    &err),
                vms);
            REQUIRE_MESSAGE(err.find(expect) != std::string::npos, err);
        }
    }
};

UPDRAFT_CASE(TstVms, payloadsAreChecked)
UPDRAFT_CASE(TstVms, theOwnersGate)
UPDRAFT_CASE(TstVms, theSystemAgentDrivesProxmoxOnly)
UPDRAFT_CASE(TstVms, anyVmIsCopiedOnlyWhereAllowed)
UPDRAFT_CASE(TstVms, anImageBecomesADisk)
UPDRAFT_CASE(TstVms, createsStartsAndDeletesItsOwn)
UPDRAFT_CASE(TstVms, suspendsAndResumesItsOwn)
UPDRAFT_CASE(TstVms, failuresStopTheRest)
UPDRAFT_CASE(TstVms, fusionArguments)
UPDRAFT_CASE(TstVms, copiesAreValidCommands)
UPDRAFT_CASE(TstVms, copiesItsOwn)
UPDRAFT_CASE(TstVms, copiesWhatItJustStopped)
UPDRAFT_CASE(TstVms, copyChecksCopyNothing)
UPDRAFT_CASE(TstVms, aFailedCopyLeavesNothing)
UPDRAFT_CASE(TstVms, fusionCopies)
UPDRAFT_CASE(TstVms, utmCopies)
UPDRAFT_CASE(TstVms, aSuspendedUtmVmIsNotCopied)
UPDRAFT_CASE(TstVms, utmArguments)
UPDRAFT_CASE(TstVms, snapshotGate)
UPDRAFT_CASE(TstVms, snapshotsRevertsAndDeletes)
UPDRAFT_CASE(TstVms, snapshotChecksChangeNothing)
UPDRAFT_CASE(TstVms, snapshotFailuresSayWhatWasLeft)
UPDRAFT_CASE(TstVms, fusionSnapshots)
UPDRAFT_CASE(TstVms, listOutputIsReadWholeOrNotAtAll)
UPDRAFT_CASE(TstVms, executorAndConfig)
