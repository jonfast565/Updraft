// libvirt, Hyper-V, Tart and VirtualBox: what their tools are told, how their answers are read, and whose files are removed. A stand-in
// plays the tools; with UPDRAFT_LIBVIRT_TESTS=1, UPDRAFT_TART_TESTS=1 or
// UPDRAFT_VIRTUALBOX_TESTS=1 one case makes, runs and deletes a real VM there.
#include "updraft/agent/BootDisk.h"
#include "updraft/agent/DiskImage.h"
#include "updraft/agent/QemuHost.h"
#include "updraft/agent/HyperVHost.h"
#include "updraft/agent/LibvirtHost.h"
#include "updraft/agent/TartHost.h"
#include "updraft/agent/VirtualBoxHost.h"
#include "updraft/agent/VmFolder.h"
#include "updraft/agent/VmRunner.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Json.h"
#include "updraft/base/Text.h"

#include "Files.h"
#include "Test.h"
#include "TestLoop.h"

#include <thread>
#include <cstdlib>
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

using namespace updraft;
using namespace updraft::agent;
using base::Text;

namespace
{

base::Process::Outcome answer(std::string out, int code = 0, std::string err = {})
{
    base::Process::Outcome o;
    o.started = true;
    o.exitCode = code;
    o.output = std::move(out);
    o.errorOutput = std::move(err);
    return o;
}

VmCreate request(const std::string& dir, const std::string& hypervisor)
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
    c.network.tart = "shared";
    c.network.virtualbox = "nat";
    return c;
}

// virsh and qemu-img: keeps what was defined and answers from it.
struct Libvirt
{
    std::vector<std::string> calls;
    std::string defined, state = "shut off", saved = "no", failing, others = "other\n";
    std::map<std::string, std::string> templates;
    bool kvm = true, uefi = false, old = false;
    std::string snapshots, info = R"({"actual-size":1000})", image = "\x89PNG\r\n\x1a\nrest";
    LibvirtHost host
    {
        "/usr/bin/virsh",
        "/usr/bin/qemu-img",
        [this](const std::string& program, const std::vector<std::string>& a)
        {
            return run(program, a);
        }
    };

    base::Process::Outcome run(const std::string& program, std::vector<std::string> a)
    {
        const bool virsh = program == "/usr/bin/virsh";

        if (virsh)
        {
            REQUIRE((a.size() > 3 && a[0] == "-q" && a[1] == "-c" && a[2] == "qemu:///session"));
            a.erase(a.begin(), a.begin() + 3);
        }

        calls.push_back((virsh ? "" : "qemu-img ") + Text::join(a, " "));

        if (!failing.empty() && a[0] == failing)
        {
            return answer({}, 1, "error: it broke\n");
        }

        if (a[0] == "list")
        {
            return answer(others);
        }

        if (a[0] == "domcapabilities")
        {
            return answer("<x/>", kvm ? 0 : 1);
        }

        if (a[0] == "define")
        {
            defined = base::Fs::readFile(a[1], 1 << 20).value_or("");

            // libvirt picks the firmware, and an old one drops a format it does not know
            if (uefi && !Text::contains(defined, "<nvram"))
            {
                defined = Text::replaceAll(
                    defined, "</os>", "<nvram template=\"/fw/VARS.fd\" format=\"raw\">/vars/lab01.fd</nvram></os>");
            }

            if (uefi && old)
            {
                defined = Text::replaceAll(defined, "format=\"qcow2\"", "format=\"raw\"");
            }
        }

        if (a[0] == "dumpxml")
        {
            return answer(templates.contains(a.back()) ? templates[a.back()] : defined);
        }

        if (a[0] == "domstate")
        {
            return answer(state + "\n\n");
        }

        if (a[0] == "dominfo")
        {
            return answer("Id:             -\nState:          shut off\nManaged save:   " + saved +
                          "\nSecurity DOI:   0\n");
        }

        if (a[0] == "snapshot-list")
        {
            return answer(snapshots);
        }

        if (a[0] == "info")
        {
            return answer(info);
        }

        if (a[0] == "screenshot")
        {
            REQUIRE(base::Fs::writeFileAtomic(a.back(), image));
        }

        if (!virsh)
        {
            REQUIRE(base::Fs::writeFileAtomic(a[0] == "convert" ? a.back() : a[4], "disk"));
        }

        return answer({});
    }

    bool called(const std::string& start) const
    {
        return std::any_of(calls.begin(), calls.end(),
                           [&](const std::string& c)
                           {
                               return c.starts_with(start);
                           });
    }
};

struct HyperV
{
    std::string script, out;
    HyperVHost::Values values;
    int code = 0;
    HyperVHost host
    {
        [this](const std::string& s, const HyperVHost::Values& v)
        {
            script = s;
            values = v;
            return answer(out, code, code ? "New-VM : no switch\n" : "");
        }
    };

    std::string value(const std::string& name) const
    {
        for (const auto& [k, v] : values)
        {
            if (k == name)
            {
                return v;
            }
        }

        return "(none)";
    }
};

// Tart: a folder for each VM, as Tart keeps them, and what it says about each.
struct Tart
{
    struct Vm
    {
        std::string state = "stopped", mac = "aa:aa:aa:aa:aa:aa";
    };

    test::TempDir home;
    std::map<std::string, Vm> vms;
    std::vector<std::string> calls, launched;
    std::string failing, says;                    // the command that fails; what `tart run` prints
    std::vector<std::string> states{ "running" }; // after `tart run`, one for each time it is asked; the last stays
    std::string macAfterRun;
    TartHost host
    {
        "/t/tart",
        home.path(),
        [this](const std::string& program, const std::vector<std::string>& a)
        {
            return run(program, a);
        },
        [this](const std::string&, const std::vector<std::string>& a, const std::string& log)
        {
            return launch(a, log);
        },
        [this](int)
        {
            ++pauses;
        }
    };
    int pauses = 0;
    std::vector<std::string> pending;

    std::string folder(const std::string& name) const { return home.path() + "/vms/" + name; }

    std::string launch(const std::vector<std::string>& a, const std::string& log)
    {
        launched = a;

        if (failing == "run")
        {
            return "no such file";
        }

        REQUIRE(base::Fs::writeFileAtomic(log, says));
        pending = states;

        if (!macAfterRun.empty())
        {
            vms[a[1]].mac = macAfterRun;
        }

        return {};
    }

    base::Process::Outcome run(const std::string& program, const std::vector<std::string>& a)
    {
        UPDRAFT_COMPARE(program, std::string("/t/tart"));
        calls.push_back(Text::join(a, " "));

        if (a[0] == failing)
        {
            return answer({}, 1, "Error: " + home.path() + "/vms broke\n");
        }

        if (a[0] == "list")
        {
            base::Json list = base::Json::Array{};

            for (const auto& [name, vm] : vms)
            {
                list.push(base::Json().set("Name", name).set("State", vm.state).set("Source", "local"));
            }

            return answer(list.dump());
        }

        const std::string name = a[0] == "clone" ? a[2] : a[1];

        if (a[0] == "create" || a[0] == "clone")
        {
            vms[name] = {};
            REQUIRE(base::Fs::makeDirs(folder(name)));
        }

        if (!vms.contains(name))
        {
            return answer({}, 2, "the specified VM \"" + name + "\" does not exist\n");
        }

        Vm& vm = vms[name];

        if (a[0] == "set")
        {
            vm.mac = a[3];
        }

        if (a[0] == "stop")
        {
            vm.state = "stopped";
        }

        if (a[0] == "delete")
        {
            base::Fs::removeTree(folder(name));
            vms.erase(name);
        }

        if (a[0] != "get")
        {
            return answer({});
        }

        if (!pending.empty())
        {
            vm.state = pending.front();
            pending.erase(pending.begin());
        }

        return answer(base::Json().set("State", vm.state).set("MACAddress", vm.mac).dump());
    }

    bool called(const std::string& start) const
    {
        return std::any_of(calls.begin(), calls.end(),
                           [&](const std::string& c)
                           {
                               return c.starts_with(start);
                           });
    }
};

// VBoxManage: keeps the VMs it was told to make, by UUID.
struct VirtualBox
{
    std::vector<std::vector<std::string>> calls;
    std::map<std::string, std::map<std::string, std::string>> vms; // UUID or name -> showvminfo
    std::string failing;
    std::pair<std::string, std::string> copied; // a disk that comes along with a clone
    int locked = 0, pauses = 0;
    VirtualBoxHost host
    {
        "/v/VBoxManage",
        [this](const std::string&, const std::vector<std::string>& a)
        {
            return run(a);
        },
        {},
        [this](int)
        {
            ++pauses;
        }
    };

    static std::string after(const std::vector<std::string>& a, const std::string& option)
    {
        const auto it = std::find(a.begin(), a.end(), option);
        return it == a.end() || it + 1 == a.end() ? std::string() : *(it + 1);
    }

    base::Process::Outcome run(const std::vector<std::string>& a)
    {
        calls.push_back(a);

        if (a[0] == failing)
        {
            return answer({}, 1, "VBoxManage: error: it broke\n");
        }

        if (a[0] == "createvm" || a[0] == "clonevm")
        {
            const std::string folder = after(a, "--basefolder") + "/" + after(a, "--name");
            REQUIRE(base::Fs::makeDirs(folder));

            vms[after(a, "--uuid")] =
            {
                {
                    "name",
                    after(a, "--name")
                },
                {
                    "VMState",
                    "poweroff"
                },
                {
                    "CfgFile",
                    folder + "/x.vbox"
                },
                {
                    "macaddress1",
                    "080027AAAAAA"
                }
            };
        }

        if (a[0] == "clonevm" && !copied.first.empty())
        {
            vms[after(a, "--uuid")].insert(copied);
        }

        if (a[0] == "createmedium" || a[0] == "convertfromraw" || a[0] == "closemedium")
        {
            return answer({});
        }

        if (a[0] == "startvm")
        {
            return locked-- > 0
                       ? answer(
                             {}, 1,
                             "VBoxManage: error: The machine 'lab01' is already locked by a session (or being locked or unlocked)\n")
                       : answer({});
        }

        if (a[0] == "sharedfolder")
        {
            return answer({});
        }

        if (!vms.contains(a[1]) && a[0] != "createvm" && a[0] != "clonevm")
        {
            return answer({}, 1, "VBoxManage: error: Could not find a registered machine\n");
        }

        if (a[0] == "modifyvm")
        {
            vms[a[1]]["macaddress1"] = Text::upperUnicode(after(a, "--mac-address1"));
        }

        if (a[0] == "storageattach")
        {
            vms[a[1]]["\"SATA-" + after(a, "--port") + "-0\""] = after(a, "--medium");
        }

        if (a[0] == "controlvm" && a[2] == "poweroff")
        {
            vms[a[1]]["VMState"] = "poweroff";
        }

        if (a[0] == "unregistervm")
        {
            if (locked-- > 0)
            {
                return answer({}, 1, "VBoxManage: error: Cannot unregister the machine 'lab01' while it is locked\n");
            }

            vms.erase(a[1]);
        }

        if (a[0] != "showvminfo")
        {
            return answer({});
        }

        std::string out;

        for (const auto& [key, value] : vms[a[1]])
        {
            out += key + "=\"" + value + "\"\n";
        }

        return answer(out);
    }

    std::string line(const std::string& command) const
    {
        for (const auto& c : calls)
        {
            if (c[0] == command)
            {
                return Text::join(c, " ");
            }
        }

        return {};
    }
};

} // namespace

class TstVmHosts
{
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

        for (const char* part :
             {
                 "<domain type=\"kvm\">", "<name>lab01</name>", "<memory unit=\"MiB\">2048</memory>", "<vcpu>2</vcpu>",
                 "<os firmware=\"efi\">", "arch=\"aarch64\" machine=\"virt\"", "<source bridge=\"virbr0\" />",
                 "enabled=\"no\" name=\"secure-boot\"", "/boot.qcow2\" />", "org.qemu.guest_agent.0"
             })
        {
            REQUIRE_MESSAGE(Text::contains(v.defined, part), part);
        }

        REQUIRE((Text::contains(v.defined, "vnc") &&
                 Text::contains(v.defined, "<listen type=\"socket\" />"))); // for pictures; no port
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

        for (const char* what : { "list", "create", "define" })
        {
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
        REQUIRE(base::Fs::existsAny(VmFolder::path(dir.path(), "lab01"))); // still its VM

        for (const auto& [failing, state] : std::map<std::string, std::string>
        {
            { "destroy", "running" },
            { "domstate", "running" },
            { "", "something new" }
        })
        {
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

        const std::vector<std::tuple<std::string, std::string, VmPower>> all
        {
            {
                "running",
                "no",
                VmPower::Running
            },
            {
                "paused",
                "no",
                VmPower::Running
            },
            {
                "shut off",
                "no",
                VmPower::Stopped
            },
            {
                "shut off",
                "yes",
                VmPower::Suspended
            },
            {
                "shut off",
                "unknown",
                VmPower::Unknown
            },
            {
                "laufend",
                "no",
                VmPower::Unknown
            },
            {
                "",
                "no",
                VmPower::Unknown
            }
        };

        for (const auto& [state, saved, power] : all)
        {
            v.state = state;
            v.saved = saved;
            REQUIRE_MESSAGE((v.host.power("u") == power), (state + "/" + saved));
        }

        v.calls.clear();
        REQUIRE((v.host.start("u").empty() && v.host.stop("u").empty() && v.host.suspend("u").empty() &&
                 v.host.resume("u").empty()));
        UPDRAFT_COMPARE(v.calls, (std::vector<std::string>{ "start u", "destroy u", "managedsave u", "start u" }));

        for (const char* good : { "user", "bridge:br0", "bridge:virbr0" })
        {
            REQUIRE_MESSAGE(LibvirtHost::validNetwork(good), good);
        }

        for (const char* bad :
             { "", "bridge:", "bridge:a b", "bridge:-x", "bridge:abcdefghijklmnop", "network:default" })
        {
            REQUIRE_MESSAGE(!LibvirtHost::validNetwork(bad), bad);
        }

        REQUIRE(LibvirtHost::newUuid() != LibvirtHost::newUuid());
        UPDRAFT_COMPARE(LibvirtHost::newUuid()[14], '4');
    }

    void libvirtDescribesOtherMachines()
    {
        VmCreate c = request("/d", "libvirt");
        c.entry.spec->arch = "amd64";
        c.entry.spec->guest = "windows";
        c.network.libvirt = "user";
        const std::string windows = LibvirtXml::domain(c, { "u", "/d/<&\"'.qcow2", {}, false });

        for (const char* part :
        {
            "<domain type=\"qemu\">", "machine=\"q35\"", "bus=\"sata\"", "e1000e", "<listen type=\"socket\" />",
            "<interface type=\"user\">", "/d/&lt;&amp;&quot;"
        })
        {
            REQUIRE_MESSAGE(Text::contains(windows, part), windows);
        }

        UPDRAFT_COMPARE(LibvirtXml::disk(windows, nullptr), std::string("/d/<&\"'.qcow2"));

        // XML that is no domain says nothing
        for (const char* bad : { "", "<", "<domain/>", "<a><b></a>", "error: x" })
        {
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
        v.templates["base"] =
            "<domain type='kvm'><name>base</name><uuid>1111</uuid><title>Mine</title><memory unit='KiB'>4194304</memory>"
            "<os firmware='efi'><type arch='x86_64' machine='q35'>hvm</type><nvram>/home/me/base_VARS.fd</nvram><boot dev='hd'/><boot dev='cdrom'/></os><devices>"
            "<disk type='file' device='disk'><source file='/home/me/base.qcow2'/><target dev='sda' bus='sata'/><boot order='1'/></disk>"
            "<disk type='file' device='cdrom'><source file='/home/me/x.iso'/><target dev='sdb' bus='sata'/></disk>"
            "<interface type='user'><mac address='52:54:00:AA:AA:AA'/><model type='e1000e'/></interface><interface type='user'><mac address='52:54:00:BB:BB:BB'/></interface>"
            "<channel type='unix'><source mode='bind' path='/run/base.sock'/><target type='virtio' name='org.qemu.guest_agent.0'/></channel></devices></domain>";
        const VmCreated made = v.host.create(c);
        REQUIRE_MESSAGE(made.code.empty(), made.error);
        UPDRAFT_COMPARE(made.mac, c.entry.mac);
        REQUIRE(v.called("qemu-img convert -O qcow2 /home/me/base.qcow2 " + VmFolder::path(dir.path(), "lab01") +
                         "/disk.qcow2"));

        for (const char* gone : { "/home/me", "base", "1111", "Mine", "cdrom", "AA:AA", "BB:BB", "<boot dev" })
        {
            REQUIRE_MESSAGE(!Text::contains(v.defined, gone), gone);
        }

        for (const char* kept : { "4194304", "bus=\"sata\"", "guest_agent", "e1000e" })
        {
            REQUIRE_MESSAGE(Text::contains(v.defined, kept), kept);
        }

        c.entry.name = "lab02";
        v.state = "running";
        REQUIRE(Text::contains(v.host.create(c).error, "must be shut off"));
        v.state = "shut off";
        v.templates["base"] = Text::replaceAll(v.templates["base"], "cdrom'>", "disk'>");
        REQUIRE(Text::contains(v.host.create(c).error, "more than one hard disk"));
        REQUIRE(!base::Fs::existsAny(VmFolder::path(dir.path(), "lab02")));
    }

    // A copy of the agent's own VM: its iPXE disk stays behind, its boot entries come along.
    void libvirtCopiesItsOwn()
    {
        test::TempDir dir;
        Libvirt v;
        v.uefi = true;
        const std::string own = VmFolder::path(dir.path(), "first"), vars = own + "/nvram.qcow2",
                          boot = own + "/boot.qcow2";
        REQUIRE((base::Fs::makeDirs(own) && VmFolder::mark(own, "u-first") && base::Fs::writeFileAtomic(vars, "v")));
        v.templates["u-first"] =
            "<domain type='kvm'><name>first</name><uuid>u-first</uuid><os firmware='efi'><type>hvm</type><nvram format='qcow2'>" +
            vars +
            "</nvram></os><devices>"
            "<disk type='file' device='disk'><source file='" +
            own +
            "/disk.qcow2'/><target dev='vda' bus='virtio'/></disk>"
            "<disk type='file' device='disk'><source file='" +
            boot + "'/><target dev='vdb' bus='virtio'/></disk></devices></domain>";
        VmCreate c = request(dir.path(), "libvirt");
        c.entry.spec.reset();
        c.sourceId = "u-first";
        const VmCreated made = v.host.create(c);
        REQUIRE_MESSAGE(made.code.empty(), made.error);
        const std::string to = VmFolder::path(dir.path(), "lab01");
        REQUIRE(v.called("qemu-img convert -O qcow2 " + own + "/disk.qcow2 " + to + "/disk.qcow2"));
        REQUIRE(v.called("qemu-img convert -f qcow2 -O qcow2 " + vars + " " + to + "/nvram.qcow2"));
        REQUIRE_MESSAGE(Text::contains(v.defined, to + "/nvram.qcow2"), v.defined);
        REQUIRE_MESSAGE(Text::contains(v.defined, "dev=\"vda\""), v.defined);
        REQUIRE_MESSAGE(!Text::contains(v.defined, own), v.defined);
        // somebody's own disk of that name is not the agent's to leave out
        REQUIRE(base::Fs::removeTree(own));
        c.entry.name = "lab02";
        REQUIRE(Text::contains(v.host.create(c).error, "more than one hard disk"));
        v.info = R"({"actual-size":1000,"virtual-size":4294967296})";
        v.templates["one"] =
            "<domain><devices><disk type='file' device='disk'><driver type='qcow2'/><source file='/d/a.qcow2'/></disk></devices></domain>";
        UPDRAFT_COMPARE(v.host.source("one").diskBytes, std::int64_t(4294967296));
    }

    void othersCopyTheirOwn()
    {
        test::TempDir dir;

        {
            HyperV v;
            VmCreate c = request(dir.path(), "hyperv");
            c.entry.spec.reset();
            c.sourceId = "6f1c";
            v.out = "id 7a\r\nmac 525400123456\r\n";
            UPDRAFT_COMPARE(v.host.create(c).id, std::string("7a"));
            UPDRAFT_COMPARE(v.value("SOURCE"), std::string("6f1c"));
            UPDRAFT_COMPARE(v.value("TEMPLATE"), std::string());
        }

        {
            Tart t;
            VmCreate c = request({}, "tart");
            c.entry.spec.reset();
            t.vms["first"] = {};
            REQUIRE((base::Fs::makeDirs(t.folder("first")) && VmFolder::mark(t.folder("first"), "m1")));
            c.sourceId = "first:m1";
            const VmCreated made = t.host.create(c);
            REQUIRE_MESSAGE(made.code.empty(), made.error);
            REQUIRE(t.called("clone first lab01"));
            c.entry.name = "lab02";
            c.sourceId = "first:another"; // the name is somebody else's VM now
            REQUIRE(Text::contains(t.host.create(c).error, "not the one this agent made"));
            REQUIRE(!t.called("clone first lab02"));
        }

        VirtualBox b;
        VmCreate c = request(dir.path(), "virtualbox");
        c.entry.name = "box02";
        c.entry.spec.reset();
        c.sourceId = "u-first";

        b.vms["u-first"] =
        {
            {
                "name",
                "first"
            },
            {
                "VMState",
                "poweroff"
            }
        };

        b.copied = { "\"SATA-1-0\"", dir.path() + "/box02/boot.vdi" };
        const VmCreated made = b.host.create(c);
        REQUIRE_MESSAGE(made.code.empty(), made.error);
        const auto called = [&](const std::string& start)
        {
            return std::any_of(b.calls.begin(), b.calls.end(),
                               [&](const auto& a)
                               {
                                   return Text::join(a, " ").starts_with(start);
                               });
        };

        REQUIRE(called("clonevm u-first --name box02"));
        REQUIRE(called("storageattach " + made.id + " --storagectl SATA --port 1 --device 0 --type hdd --medium none"));
        REQUIRE(called("closemedium disk " + dir.path() + "/box02/boot.vdi --delete"));
    }

    void saysWhatACopyTakes()
    {
        HyperV v;
        v.out = "disk 21474836480\r\nfiles 5000\r\nfree 90000\r\n";
        const VmSource windows = v.host.source("6f1c");
        UPDRAFT_COMPARE(windows.diskBytes, std::int64_t(20) << 30);
        REQUIRE((windows.copyBytes == 5000 && windows.freeBytes == 90000));
        v.out = "disk \r\n";
        UPDRAFT_COMPARE(v.host.source("6f1c").diskBytes, std::int64_t(-1));
        const std::string said = "UUID: x\nCapacity:       4096 MBytes\nSize on disk:   2 MBytes\n";
        UPDRAFT_COMPARE(VirtualBoxHost::mebibytes(said, "Capacity:"), std::int64_t(4096));
        UPDRAFT_COMPARE(VirtualBoxHost::mebibytes(said, "Size on disk:"), std::int64_t(2));

        for (const char* bad :
        {
            "", "Capacity:", "Capacity: x MBytes", "Capacity: -4 MBytes", "Capacity: 99999999999 MBytes",
            "Capacity: 4 GBytes"
        })
        {
            REQUIRE_MESSAGE(VirtualBoxHost::mebibytes(bad, "Capacity:") == -1, bad);
        }
    }

    // Every VM each of them knows, by the reference create() takes.
    void theyListTheirVms()
    {
        std::string why, said;
        int code = 0;
        const VmHost::Exec exec = [&](const std::string&, const std::vector<std::string>&)
        {
            return answer(said, code, code ? "no\n" : "");
        };

        const auto show = [&](VmHost& host)
        {
            std::string out;

            for (const VmOther& o : host.others(&why).value_or(std::vector<VmOther>{}))
            {
                out += o.name + "|" + o.templateRef + "|" + o.sourceId + "|" + std::to_string(int(o.power)) + "\n";
            }

            return out;
        };

        UtmHost utm(exec);
        said = "A1-B2 stopped Windows 11\nC3-D4 started x\n\nbroken\n";
        UPDRAFT_COMPARE(show(utm), std::string("Windows 11||A1-B2|1\nx||C3-D4|3\n"));
        REQUIRE(Text::contains(UtmHost::kList, "is not running"));
        VirtualBoxHost box("/v/VBoxManage", exec, exec, [](int) {});
        said = "\"Win \"7\" {x}\" {0c0c0c0c-1111-2222-3333-444444444444}\n<inaccessible>\n";
        UPDRAFT_COMPARE(show(box), std::string("Win \"7\" {x}|0c0c0c0c-1111-2222-3333-444444444444||0\n"));
        LibvirtHost virt("/l/virsh", "/l/qemu-img", exec);
        said = "lab01\nMy VM\n--all\n\n";
        UPDRAFT_COMPARE(show(virt), std::string("lab01|lab01||0\nMy VM|My VM||0\n"));
        HyperVHost hyperv(
            [&](const std::string&, const HyperVHost::Values&)
            {
                return answer(said, code);
            });
        said = "vm 1111-2222 Off Windows 11\r\nvm 3333 Saved b\r\nnoise\r\n";
        UPDRAFT_COMPARE(show(hyperv), std::string("Windows 11||1111-2222|1\nb||3333|2\n"));
        code = 1;

        for (VmHost* h : std::initializer_list<VmHost*>{ &utm, &box, &virt, &hyperv })
        {
            why.clear();
            REQUIRE((!h->others(&why) && !why.empty()));
        }

        Tart t;
        t.vms["mine"] = {};
        UPDRAFT_COMPARE(show(t.host), std::string("mine|mine||1\n"));

        test::TempDir home;
        const std::string vms = home.path() + "/Virtual Machines.localized/", listed = home.path() + "/elsewhere/a.vmx";

        for (const std::string& folder :
        {
            vms + "One.vmwarevm", home.path() + "/elsewhere", home.path() + "/Library/Application Support/VMware Fusion"
        })
        {
            REQUIRE(base::Fs::makeDirs(folder));
        }

        REQUIRE(base::Fs::writeFileAtomic(vms + "One.vmwarevm/One.vmx", "displayName = \"Windows 11\"\n"));
        REQUIRE(base::Fs::writeFileAtomic(listed, "memsize = \"1\"\n"));
        REQUIRE(base::Fs::writeFileAtomic(home.path() + "/Library/Application Support/VMware Fusion/vmInventory",
                                          "vmlist1.config = \"" + listed + "\"\nvmlist2.config = \"" + home.path() +
                                              "/gone.vmx\"\nvmlist3.config = \"\"\nvmlist4.config = \"" + vms +
                                              "One.vmwarevm/One.vmx\"\n"));
        FusionHost fusion("/f/vmcli", "/f/vmrun", exec, {}, {}, home.path());
        UPDRAFT_COMPARE(show(fusion), "Windows 11|" + vms + "One.vmwarevm/One.vmx||0\na|" + listed + "||0\n");
    }

    // Folders the owner shares with the original stay the original's.
    void aStrangersCopySharesNothing()
    {
        test::TempDir dir;
        VirtualBox v;

        v.vms["Windows 11"] =
        {
            {
                "name",
                "Windows 11"
            },
            {
                "VMState",
                "poweroff"
            }
        };

        v.copied = { "SharedFolderNameMachineMapping1", "home" };
        VmCreate c = request(dir.path(), "virtualbox");
        c.entry.spec.reset();
        c.entry.fromVm = c.templateRef = "Windows 11";
        const VmCreated made = v.host.create(c);
        REQUIRE_MESSAGE(made.code.empty(), made.error);
        UPDRAFT_COMPARE(v.line("sharedfolder"), "sharedfolder remove " + made.id + " --name home");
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

        for (const char* value : { "lab01", "Lab Switch", "52:54" })
        {
            REQUIRE(!Text::contains(v.script, value)); // never script text
        }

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

        for (const auto& [state, power] : std::map<std::string, VmPower>
        {
            { "Off", VmPower::Stopped },
            { "Saved", VmPower::Suspended },
            { "Running", VmPower::Running },
            { "Paused", VmPower::Running },
            { "Saving", VmPower::Unknown }
        })
        {
            v.out = "state " + state + "\r\n";
            REQUIRE_MESSAGE((v.host.power("6f1c") == power), state);
        }

        for (const char* script :
        {
            HyperVHost::kCreate, HyperVHost::kStart, HyperVHost::kStop, HyperVHost::kSuspend, HyperVHost::kDelete,
            HyperVHost::kPower, HyperVHost::kLook
        })
        {
            REQUIRE(!Text::contains(script, "\""));
        }

        REQUIRE((HyperVHost::validSwitch("Default Switch") && HyperVHost::validSwitch("Büro")));

        for (const char* bad : { "", "a*", "a?", "[a]", "a\nb" })
        {
            REQUIRE(!HyperVHost::validSwitch(bad));
        }
    }

    // Windows' own PowerShell reads the scripts without an error, and a value arrives as it was sent, never run as code.
    void hyperVScriptsAreSound()
    {
#ifndef _WIN32
        UPDRAFT_SKIP("needs Windows PowerShell");
#endif
        const auto run = HyperVHost::powerShell(HyperVHost::defaultPowerShell());

        const std::string parse =
            "$e = $null\n$t = [System.Management.Automation.PSParser]::Tokenize($env:UPDRAFT_VM_SCRIPT, [ref]$e)\n'errors ' + $e.Count\n'tokens ' + ($t.Count -gt 5)";
        for (const char* script :
        {
            HyperVHost::kCreate, HyperVHost::kStart, HyperVHost::kStop, HyperVHost::kSuspend, HyperVHost::kDelete,
            HyperVHost::kPower, HyperVHost::kLook
        })
        {
            const auto o = run(parse, { { "SCRIPT", script } });
            REQUIRE_MESSAGE(o.ok(), o.errorOutput);
            REQUIRE_MESSAGE((Text::contains(o.output, "errors 0") && Text::contains(o.output, "tokens True")),
                            o.output);
        }

        const std::string value = "a'; $(exit 3) \" & calc `x` %PATH%";
        UPDRAFT_COMPARE(Text::trimmed(run("$env:UPDRAFT_VM_V", { { "V", value } }).output), value);
        // without the Hyper-V module every op says why
        HyperVHost host(run);
        REQUIRE(!host.start("00000000-0000-0000-0000-000000000000").empty());
        REQUIRE((host.power("00000000-0000-0000-0000-000000000000") == VmPower::Unknown));
    }

    void tartMakesStartsAndDeletes()
    {
        Tart v;
        VmCreate c = request("/unused", "tart");
        c.bootDisk = v.home.path() + "/b.img";
        REQUIRE(base::Fs::writeFileAtomic(c.bootDisk, "fat"));
        const VmCreated made = v.host.create(c);
        REQUIRE_MESSAGE(made.code.empty(), made.error);
        UPDRAFT_COMPARE(made.mac, c.entry.mac);
        REQUIRE(made.id.starts_with("lab01:"));
        REQUIRE(v.called("create lab01 --linux --disk-size 22")); // 20 GiB in Tart's units
        REQUIRE(v.called("set lab01 --mac 52:54:00:12:34:56 --cpu 2 --memory 2048"));
        UPDRAFT_COMPARE(v.host.create(c).code, std::string("exists"));

        UPDRAFT_COMPARE(v.host.start(made.id), std::string());

        const std::vector<std::string> run
        {
            "run", "lab01", "--no-graphics", "--no-audio", "--no-clipboard",
            "--disk=" + v.folder("lab01") + "/updraft-boot.img:ro"
        };

        UPDRAFT_COMPARE(v.launched, run);
        REQUIRE((v.host.power(made.id) == VmPower::Running));
        v.launched.clear();
        UPDRAFT_COMPARE(v.host.start(made.id), std::string()); // it runs: not a second time
        REQUIRE(v.launched.empty());
        v.calls.clear();
        REQUIRE(!v.host.suspend(made.id).empty()); // it would end the VM
        REQUIRE(v.calls.empty());
        UPDRAFT_COMPARE(v.host.stop(made.id), std::string());
        UPDRAFT_COMPARE(v.host.resume(made.id), std::string());
        UPDRAFT_COMPARE(v.launched, run); // the same network and disks again
        UPDRAFT_COMPARE(v.host.remove(made.id), std::string());
        REQUIRE((v.called("stop lab01") && v.called("delete lab01") && !base::Fs::existsAny(v.folder("lab01"))));

        UPDRAFT_COMPARE(TartHost::runArgs("a", "host", "").back(), std::string("--net-host"));
        UPDRAFT_COMPARE(TartHost::runArgs("a", "bridged:en0", "").back(), std::string("--net-bridged=en0"));

        for (const char* good : { "shared", "host", "bridged:en0" })
        {
            REQUIRE_MESSAGE(TartHost::validNetwork(good), good);
        }

        for (const char* bad : { "", "bridged:", "bridged:list", "bridged:a b", "bridged:-x", "softnet" })
        {
            REQUIRE_MESSAGE(!TartHost::validNetwork(bad), bad);
        }
    }

    // Another VM that took the name is not the agent's: nothing is done to it.
    void tartKnowsItsOwnVm()
    {
        Tart v;
        const VmCreated made = v.host.create(request("/unused", "tart"));
        REQUIRE(base::Fs::removeTree(v.folder("lab01")));
        REQUIRE(base::Fs::makeDirs(v.folder("lab01")));
        v.calls.clear();

        for (const std::string& id :
             { made.id, std::string("lab01"), std::string("lab01:"), std::string("../lab01:x"), std::string() })
        {
            REQUIRE(!v.host.start(id).empty());
            REQUIRE(!v.host.stop(id).empty());
            REQUIRE(!v.host.remove(id).empty());
            REQUIRE((v.host.power(id) == VmPower::Unknown));
        }

        REQUIRE((v.calls.empty() && v.launched.empty()));
    }

    void tartCopiesATemplate()
    {
        Tart v;
        v.vms["base"] = {};
        v.vms["busy"] = { "running", "aa:aa:aa:aa:aa:ab" };
        v.vms["asleep"] = { "suspended", "aa:aa:aa:aa:aa:ac" };
        VmCreate c = request("/unused", "tart");
        c.entry.spec.reset();

        for (const char* bad : { "busy", "asleep", "ghcr.io/someone/image:latest", "gone" })
        { // an unknown one would be fetched
            c.templateRef = bad;
            UPDRAFT_COMPARE(v.host.create(c).code, std::string("tool"));
        }

        REQUIRE(!v.called("clone"));
        c.templateRef = "base";
        const VmCreated made = v.host.create(c);
        REQUIRE_MESSAGE(made.code.empty(), made.error);
        UPDRAFT_COMPARE(made.mac, c.entry.mac);
        REQUIRE(v.called("clone base lab01"));
        const auto env = TartHost::variables("/h");
        REQUIRE(std::any_of(env.begin(), env.end(),
                            [](const auto& e)
                            {
                                return e.first == "TART_NO_AUTO_PRUNE";
                            }));
    }

    void tartFailures()
    {
        for (const char* what : { "list", "create" })
        {
            Tart v;
            v.failing = what;
            const VmCreated made = v.host.create(request("/unused", "tart"));
            UPDRAFT_COMPARE(made.code, std::string("tool"));
            REQUIRE(made.id.empty());
            REQUIRE_MESSAGE((Text::contains(made.error, "broke") && !Text::contains(made.error, v.home.path())),
                            made.error);
        }

        Tart half; // made, then not set up: it is the agent's, so it can be deleted
        half.failing = "set";
        const VmCreated made = half.host.create(request("/unused", "tart"));
        UPDRAFT_COMPARE(made.code, std::string("tool"));
        UPDRAFT_COMPARE(half.host.remove(made.id), std::string());

        Tart v;
        const std::string id = v.host.create(request("/unused", "tart")).id;
        v.says = "starting\nThe number of VMs exceeds the system limit\n";
        v.states = { "stopped", "stopped", "running", "running", "stopped" }; // it held the lock, then gave up
        REQUIRE_MESSAGE(Text::contains(v.host.start(id), "exceeds the system limit"), v.host.start(id));
        v.states = { "stopped" };
        REQUIRE(!v.host.start(id).empty());
        v.states = { "stopped", "stopped", "running" };
        v.macAfterRun = "aa:bb:cc:00:00:02";
        REQUIRE(Text::contains(v.host.start(id), "another MAC"));
        v.failing = "get";
        v.calls.clear();
        REQUIRE(!v.host.remove(id).empty()); // not known what it is doing
        REQUIRE(!v.called("delete"));
    }

    void virtualBoxMakesAndDeletes()
    {
        test::TempDir dir;
        VirtualBox v;
        VmCreate c = request(dir.path(), "virtualbox");
        c.entry.mac = "08:00:27:12:34:ab";
        c.bootDisk = dir.path() + "/b.img";
        c.network.virtualbox = "bridged:en0: Wi-Fi";
        const VmCreated made = v.host.create(c);
        REQUIRE_MESSAGE(made.code.empty(), made.error);
        UPDRAFT_COMPARE(made.mac, c.entry.mac);
        const std::string folder = VmFolder::path(dir.path(), "lab01");
        UPDRAFT_COMPARE(v.line("createvm"), "createvm --name lab01 --basefolder " + dir.path() + " --uuid " + made.id +
                                                " --ostype Debian_arm64 --register --platform-architecture arm");

        for (const char* part :
             {
                 "--memory 2048", "--cpus 2", "--firmware efi",
                 "--nic1 bridged --bridge-adapter1 en0: Wi-Fi --mac-address1 0800271234ab", "--chipset armv8virtual"
             })
        {
            REQUIRE_MESSAGE(Text::contains(v.line("modifyvm"), part), v.line("modifyvm"));
        }

        UPDRAFT_COMPARE(v.line("createmedium"),
                        "createmedium disk --filename " + folder + "/disk.vdi --size 20480 --format VDI");
        UPDRAFT_COMPARE(v.line("convertfromraw"),
                        "convertfromraw " + c.bootDisk + " " + folder + "/boot.vdi --format VDI");
        UPDRAFT_COMPARE(v.host.create(c).code, std::string("exists"));

        c.entry.spec->arch = "amd64";
        c.entry.name = "lab02";
        v.calls.clear();
        REQUIRE(v.host.create(c).code.empty());
        REQUIRE(!Text::contains(v.line("createvm"), "--platform-architecture"));
        REQUIRE(Text::contains(v.line("modifyvm"), "--ioapic on"));

        v.vms[made.id]["VMState"] = "running";
        v.locked = 2;
        v.calls.clear();
        UPDRAFT_COMPARE(v.host.remove(made.id), std::string());
        UPDRAFT_COMPARE(v.line("controlvm"), "controlvm " + made.id + " poweroff");
        UPDRAFT_COMPARE(v.line("unregistervm"), "unregistervm " + made.id + " --delete");
        UPDRAFT_COMPARE(v.pauses, 2);
        REQUIRE(!base::Fs::existsAny(folder));
    }

    void virtualBoxFailures()
    {
        test::TempDir dir;
        const VmCreate c = request(dir.path(), "virtualbox");
        const std::string folder = VmFolder::path(dir.path(), "lab01");
        VirtualBox none;
        none.failing = "createvm";
        UPDRAFT_COMPARE(none.host.create(c).code, std::string("tool"));
        REQUIRE(!base::Fs::existsAny(folder));
        VirtualBox v; // half made: the agent's, so it can be deleted
        v.failing = "storagectl";
        const VmCreated made = v.host.create(c);
        UPDRAFT_COMPARE(made.code, std::string("tool"));
        REQUIRE((Text::contains(made.error, "it broke") && !made.id.empty()));
        v.failing.clear();
        const auto refused = [&](const std::string& words)
        {
            v.calls.clear();
            REQUIRE(Text::contains(v.host.remove(made.id), words));
            REQUIRE((v.line("unregistervm").empty() && base::Fs::existsAny(folder)));
        };

        v.vms[made.id]["\"SATA-1-0\""] = "/home/me/photos.vdi"; // --delete would take it along
        refused("outside its own folder");
        v.vms[made.id]["\"SATA-1-0\""] = "/home/me/x.iso";
        v.vms[made.id]["VMState"] = "restoring";
        refused("did not say clearly");
        v.vms[made.id]["VMState"] = "poweroff";
        v.vms[made.id]["CfgFile"] = dir.path() + "/x.vbox";
        refused("not marked");
        v.vms[made.id]["CfgFile"] = folder + "/x.vbox";
        UPDRAFT_COMPARE(v.host.remove(made.id), std::string());
        REQUIRE(!v.host.remove(made.id).empty());
    }

    void virtualBoxCopiesATemplateAndReadsAnswers()
    {
        test::TempDir dir;
        VirtualBox v;
        VmCreate c = request(dir.path(), "virtualbox");
        c.entry.spec.reset();
        c.templateRef = "base";
        REQUIRE(Text::contains(v.host.create(c).error, "Could not find"));

        v.vms["base"] =
        {
            {
                "VMState",
                "saved"
            }
        };

        REQUIRE(Text::contains(v.host.create(c).error, "must be off"));

        v.vms["base"] =
        {
            {
                "VMState",
                "poweroff"
            }
        };

        const VmCreated made = v.host.create(c);
        REQUIRE_MESSAGE(made.code.empty(), made.error);
        UPDRAFT_COMPARE(made.mac, c.entry.mac);
        REQUIRE(Text::contains(v.line("modifyvm"), "--nic2 none"));

        v.calls.clear();
        v.locked = 2; // it was only just powered off
        REQUIRE((v.host.start("u").empty() && v.line("startvm") == "startvm u --type headless"));
        UPDRAFT_COMPARE(v.pauses, 2);
        v.locked = 1000;
        REQUIRE(Text::contains(v.host.start("u"), "locked"));
        UPDRAFT_COMPARE(
            VirtualBoxHost::foreignDisk(
                { { "SATA-0-0", "/v/lab01/disk.vdi" }, { "SATA-1-0", "none" }, { "SATA-ImageUUID-0-0", "x" } },
                "/v/lab01"),
            std::string());
        UPDRAFT_COMPARE(VirtualBoxHost::foreignDisk({ { "SATA-0-0", "/v/lab01/../lab02/d.vdi" } }, "/v/lab01"),
                        std::string("/v/lab01/../lab02/d.vdi"));
        const auto info = VirtualBoxHost::infoFrom(
            "name=\"a\"\r\ncpus=2\n\"SATA-0-0\"=\"/v/d.vdi\"\nCfgFile=\"C:\\\\v\\\\a.vbox\"\ndescription=\"x\nVMState=\"running\"\nVMState=\"poweroff\"\nrubbish\n=\"\"\n");
        UPDRAFT_COMPARE(info.at("cpus"), std::string("2"));
        UPDRAFT_COMPARE(info.at("SATA-0-0"), std::string("/v/d.vdi"));
        UPDRAFT_COMPARE(info.at("CfgFile"), std::string("C:\\v\\a.vbox"));
        UPDRAFT_COMPARE(info.at("VMState"), std::string("running"));

        const std::map<std::string, VmPower> states
        {
            {
                "poweroff",
                VmPower::Stopped
            },
            {
                "aborted",
                VmPower::Stopped
            },
            {
                "saved",
                VmPower::Suspended
            },
            {
                "running",
                VmPower::Running
            },
            {
                "paused",
                VmPower::Running
            },
            {
                "saving",
                VmPower::Unknown
            },
            {
                "",
                VmPower::Unknown
            }
        };

        for (const auto& [state, power] : states)
        {
            REQUIRE_MESSAGE((VirtualBoxHost::powerFrom(state) == power), state);
        }

        for (const char* bad : { "", "08002712345", "08002712345G", "010027123456" })
        {
            UPDRAFT_COMPARE(VirtualBoxHost::macFrom(bad), std::string());
        }

        for (const char* good : { "nat", "hostonly:vboxnet0", "hostonlynet:Lab", "natnetwork:n", "bridged:en0: Wi-Fi" })
        {
            REQUIRE_MESSAGE(VirtualBoxHost::validNetwork(good), good);
        }

        for (const char* bad : { "", "nat:x", "bridged", "bridged:", "bridged:a\nb", "generic:x" })
        {
            REQUIRE_MESSAGE(!VirtualBoxHost::validNetwork(bad), bad);
        }
    }

    // The owner's gate for the new ones: their network must exist there, and Hyper-V runs the host's architecture only.
    void theRunnerKnowsThem()
    {
        AgentConfig::Vms config;
        config.enabled = true;
        config.hypervisors = { "libvirt", "hyperv" };
        config.networks["lab"].libvirt = "user";
        config.networks["both"].libvirt = "user";
        config.networks["both"].hyperv = "Lab Switch";
        VmRunner::Options o;
        o.config = config;
        VmRunner runner(
            test::TestLoop::loop(), o, {},
            R"([{"name":"lab09","hypervisor":"libvirt","id":"u"},{"name":"lab08","hypervisor":"hyperv","id":"g"},{"name":"lab07","hypervisor":"xen","id":"x"}])");
        UPDRAFT_COMPARE(runner.owned().size(), std::size_t(2));
        fleet::VmEntry e = request("/d", "libvirt").entry;
        e.boot = "disk";
        UPDRAFT_COMPARE(runner.refusal({ { e } }), std::string());
        e.hypervisor = "hyperv";
        UPDRAFT_COMPARE(runner.refusal({ { e } }), std::string("network"));
        e.network = "both";
        e.spec->arch = VmRunner::nativeArch();
        UPDRAFT_COMPARE(runner.refusal({ { e } }), std::string());
        e.spec->arch = e.spec->arch == "arm64" ? "amd64" : "arm64";
        UPDRAFT_COMPARE(runner.refusal({ { e } }), std::string("arch"));
        fleet::VmEntry shot;
        shot.op = fleet::VmEntry::Op::Snapshot;
        shot.name = "lab09";
        UPDRAFT_COMPARE(runner.refusal({ { shot } }), std::string());
        o.config.maxSnapshots = 0;
        VmRunner none(
            test::TestLoop::loop(), o, {},
            R"([{"name":"lab09","hypervisor":"libvirt","id":"u"},{"name":"lab08","hypervisor":"hyperv","id":"g"}])");
        UPDRAFT_COMPARE(none.refusal({ { shot } }), std::string("snapshots-off"));
        shot.name = "lab08";
        shot.snapshot = "s";
        UPDRAFT_COMPARE(runner.refusal({ { shot } }), std::string("snapshots-unsupported"));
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
        UPDRAFT_COMPARE(*names, (std::vector<std::string>{ "before", "by hand" }));
        v.info =
            R"({"actual-size":5000,"snapshots":[{"name":"before","vm-state-size":700},{"name":"by hand","vm-state-size":0}]})";
        const auto space = v.host.space(made.id);
        REQUIRE((space && space->states && space->freeBytes > 0));
        UPDRAFT_COMPARE(space->states->at("before"), std::int64_t(700));
        UPDRAFT_COMPARE(space->memoryBytes, std::int64_t(2048) << 20);
        UPDRAFT_COMPARE(space->total(), std::int64_t(10000)); // the disk and the variables
        v.info = "not json";
        REQUIRE(!v.host.space(made.id));

        v.saved = "yes"; // suspended: its memory would be missing from a snapshot, and must not start on older disks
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
        o.config.hypervisors = { "libvirt" };
        o.hosts["libvirt"] = std::shared_ptr<VmHost>(&v.host, [](VmHost*) {});
        o.hosts["utm"] = std::make_shared<UtmHost>(
            [](const std::string&, const std::vector<std::string>&)
            {
                return answer({});
            });
        const std::string registry =
            R"([{"name":"lab01","hypervisor":"libvirt","id":"u-1"},{"name":"mac01","hypervisor":"utm","id":"u-2"}])";
        VmRunner::Picture job;
        UPDRAFT_COMPARE(VmRunner(test::TestLoop::loop(), o, {}, registry).picture("lab01", &job),
                        std::string("pictures-off"));
        o.config.pictures = true;
        VmRunner runner(test::TestLoop::loop(), o, {}, registry);
        UPDRAFT_COMPARE(runner.picture("other", &job), std::string("not-ours"));
        UPDRAFT_COMPARE(runner.picture("mac01", &job), std::string("hypervisor-off"));
        UPDRAFT_COMPARE(runner.picture("lab01", &job), std::string());
        std::string image;
        UPDRAFT_COMPARE(job(&image), std::string());
        UPDRAFT_COMPARE(image, v.image);
        const std::string call = v.calls.back(), file = call.substr(call.find("--file ") + 7);
        REQUIRE(!base::Fs::existsAny(base::Fs::utf8(base::Fs::path(file).parent_path()))); // nothing stays
        v.image = "<html>";
        REQUIRE(Text::contains(job(&image), "no picture"));
        v.state = "shut off";
        UPDRAFT_COMPARE(job(&image), std::string("it is not running"));
        o.config.hypervisors.push_back("utm");
        UPDRAFT_COMPARE(VmRunner(test::TestLoop::loop(), o, {}, registry).picture("mac01", &job),
                        std::string("pictures-unsupported"));
    }

    // An empty VM of its own: it stops in the firmware, which is enough of a screen and of memory to save.
    void aRealFusion()
    {
        const char* on = std::getenv("UPDRAFT_FUSION_TESTS");
        if (!on || std::string(on) != "1")
        {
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
        c.bootDisk = dir.path() + "/b.img";
        REQUIRE(base::Fs::writeFileAtomic(c.bootDisk, std::string(1 << 20, '\0')));
        const VmCreated made = host.create(c);
        REQUIRE_MESSAGE(made.code.empty(), made.error);

        struct Gone
        {
            FusionHost& host;
            std::string id;

            ~Gone()
            {
                if (host.power(id) == VmPower::Running)
                {
                    (void)host.stop(id);
                }

                (void)host.remove(id);
            }
        } gone{ host, made.id };

        UPDRAFT_COMPARE(host.takeSnapshot(made.id, "off"), std::string());
        UPDRAFT_COMPARE(host.start(made.id), std::string());
        REQUIRE((host.power(made.id) == VmPower::Running));
        std::this_thread::sleep_for(std::chrono::seconds(5));
        const std::string picture = dir.path() + "/screen.png";
        UPDRAFT_COMPARE(host.picture(made.id, picture), std::string());
        UPDRAFT_COMPARE(VmRunner::pictureType(base::Fs::readFile(picture, VmRunner::kMaxPicture).value_or("")),
                        std::string("png"));
        const auto before = host.space(made.id);
        UPDRAFT_COMPARE(host.takeSnapshot(made.id, "on"), std::string());
        const auto after = host.space(made.id);
        REQUIRE((before && after && after->total() > before->total()));
        UPDRAFT_COMPARE(host.snapshots(made.id, nullptr).value_or(std::vector<std::string>{}),
                        (std::vector<std::string>{ "off", "on" }));
        const std::string memory = c.entry.name + "-Snapshot2.vmem";
        REQUIRE(std::any_of(after->files.begin(), after->files.end(),
                            [&](const auto& f)
                            {
                                return base::Fs::utf8(base::Fs::path(f.first).filename()) == memory && f.second > 0;
                            }));
        UPDRAFT_COMPARE(host.stop(made.id), std::string());
        UPDRAFT_COMPARE(host.revertTo(made.id, "on"), std::string());
        REQUIRE((host.power(made.id) == VmPower::Suspended)); // with its memory
        UPDRAFT_COMPARE(host.revertTo(made.id, "off"), std::string());
        REQUIRE((host.power(made.id) == VmPower::Stopped));
        UPDRAFT_COMPARE(host.deleteSnapshot(made.id, "on"), std::string());
        UPDRAFT_COMPARE(host.snapshots(made.id, nullptr).value_or(std::vector<std::string>{}),
                        std::vector<std::string>{ "off" });
        aRealCopy(host, made.id, c, "00:50:56:00:12:35", true);
    }

    // Whether `variable` asks for a real VM; says how to when it does not.
    static bool asked(const char* variable, const char* where)
    {
        const char* on = std::getenv(variable);
        if (on && std::string(on) == "1")
        {
            return true;
        }

        MESSAGE("skipped: set " << variable << "=1 " << where);
        return false;
    }

    static std::string envValue(const char* variable)
    {
        const char* value = std::getenv(variable);
        return value ? value : "";
    }

    // A copy of a VM that is off and was made with a boot disk: a machine of its own, and the original stays as it was.
    static void aRealCopy(VmHost& host, const std::string& original, VmCreate c, const std::string& mac, bool starts)
    {
        const VmSource size = host.source(original);
        MESSAGE("disk " << size.diskBytes << ", to copy " << size.copyBytes << ", free " << size.freeBytes);
        c.entry.name += "-copy";
        c.entry.mac = mac;
        c.entry.spec.reset();
        c.bootDisk.clear();
        c.sourceId = original;
        c.sourceHasBootDisk = true;
        const VmCreated made = host.create(c);

        struct Gone
        {
            VmHost& host;
            std::string id;

            ~Gone()
            {
                if (!id.empty() && host.power(id) != VmPower::Unknown)
                {
                    (void)host.remove(id);
                }
            }
        } gone{ host, made.id };

        REQUIRE_MESSAGE(made.code.empty(), made.error);
        UPDRAFT_COMPARE(made.mac, mac);
        REQUIRE(made.id != original);
        REQUIRE((host.power(made.id) == VmPower::Stopped));
        const std::string why = host.start(made.id);
        REQUIRE_MESSAGE(why.empty() == starts, why);

        if (starts)
        {
            REQUIRE((host.power(made.id) == VmPower::Running));
        }

        REQUIRE((host.power(original) == VmPower::Stopped));
        UPDRAFT_COMPARE(host.remove(made.id), std::string());
        REQUIRE((host.power(original) == VmPower::Stopped));
        c.sourceId = "not-there";
        REQUIRE(!host.create(c).code.empty());
        c.sourceId = original; // and one that failed is not in the way
        const VmCreated again = host.create(c);
        gone.id = again.id;
        REQUIRE_MESSAGE(again.code.empty(), again.error);
    }

    // An empty VM made, run, stopped and deleted: what each new provider must do for real.
    static void aRealLife(VmHost& host, VmCreate c, const std::string& dir, bool suspends)
    {
        c.entry.name = "updraft-test-" + LibvirtHost::newUuid().substr(0, 8);
        c.entry.spec->arch = VmRunner::nativeArch();
        c.entry.spec->memoryMib = 1024;
        c.entry.spec->diskGib = 4;
        c.bootDisk = dir + "/b.img";

        const std::string loader = envValue("UPDRAFT_VM_LOADER");
        const auto arch =
            c.entry.spec->arch == "arm64" ? fleet::BootProfile::Arch::Arm64 : fleet::BootProfile::Arch::Amd64;
        if (loader.empty())
        {
            REQUIRE(base::Fs::writeFileAtomic(c.bootDisk, std::string(1 << 20, '\0')));
        }
        else
        {
            UPDRAFT_COMPARE(BootDisk::write(c.bootDisk, arch, loader, "http://192.0.2.1/boot.ipxe"), std::string());
        }

        const VmCreated made = host.create(c);

        struct Gone
        {
            VmHost& host;
            std::string id;

            ~Gone()
            {
                if (!id.empty() && host.power(id) != VmPower::Unknown)
                {
                    (void)host.remove(id);
                }
            }
        } gone{ host, made.id };

        REQUIRE_MESSAGE(made.code.empty(), made.error);
        UPDRAFT_COMPARE(made.mac, c.entry.mac);
        REQUIRE((host.power(made.id) == VmPower::Stopped));
        UPDRAFT_COMPARE(host.start(made.id), std::string());
        REQUIRE((host.power(made.id) == VmPower::Running));

        if (suspends)
        {
            UPDRAFT_COMPARE(host.suspend(made.id), std::string());
            REQUIRE((host.power(made.id) == VmPower::Suspended));
            UPDRAFT_COMPARE(host.resume(made.id), std::string());
        }

        UPDRAFT_COMPARE(host.stop(made.id), std::string());
        REQUIRE((host.power(made.id) == VmPower::Stopped));
        aRealCopy(host, made.id, c, "52:54:00:12:34:58", suspends); // Tart's has nothing to boot without the boot disk
        UPDRAFT_COMPARE(host.start(made.id), std::string());

        if (suspends)
        {
            UPDRAFT_COMPARE(host.suspend(made.id), std::string());
        }

        UPDRAFT_COMPARE(host.remove(made.id), std::string());
        REQUIRE((host.power(made.id) == VmPower::Unknown));
    }

    // In the user's own UTM, which has no other library: only VMs this test made are touched.
    void aRealUtm()
    {
        if (!asked("UPDRAFT_UTM_TESTS", "on a Mac with UTM, whose VMs this program may control"))
        {
            return;
        }

        test::TempDir dir;
        UtmHost host(VmHost::processExec(120000));
        VmCreate c = request(dir.path(), "utm");
        c.network.utm = "shared";
        aRealLife(host, c, dir.path(), true);

        c.entry.name = "updraft-test-drives"; // the copy has the original's disk and not its boot disk
        c.entry.spec->arch = VmRunner::nativeArch();
        c.bootDisk = dir.path() + "/b.img";
        const VmCreated first = host.create(c);
        VmCreate copy = c;
        copy.entry.name += "-copy";
        copy.entry.mac = "52:54:00:12:34:59";
        copy.entry.spec.reset();
        copy.bootDisk.clear();
        copy.sourceId = first.id;
        copy.sourceHasBootDisk = true;
        const VmCreated second = host.create(copy);
        const auto drives = [](const std::string& id)
        {
            const auto o = VmHost::processExec(60000)(
                "/usr/bin/osascript",
                {
                    "-e", "tell application \"UTM\"", "-e",
                    "set cfg to configuration of virtual machine id \"" + id + "\"", "-e", "set all to drives of cfg",
                    "-e", "return count of all", "-e", "end tell"
                });
            return Text::trimmed(o.output);
        };

        const std::string had = drives(first.id), has = drives(second.id);

        for (const std::string& id : { first.id, second.id })
        {
            UPDRAFT_COMPARE(host.remove(id), std::string());
        }

        UPDRAFT_COMPARE(had, std::string("2"));
        UPDRAFT_COMPARE(has, std::string("1"));
    }

    // UPDRAFT_IMAGE_TESTS names the hypervisor, UPDRAFT_VM_IMAGE a Debian cloud image (.qcow2), UPDRAFT_VM_CALLBACK an address of this computer that guests reach, and
    // UPDRAFT_VM_CALLS the log of a web server there (python3 -m http.server). The guest calls it each time it starts, with its name, ids and disk.
    void aRealImage()
    {
        const std::string hypervisor = envValue("UPDRAFT_IMAGE_TESTS");

        if (hypervisor.empty())
        {
            UPDRAFT_SKIP(
                "set UPDRAFT_IMAGE_TESTS=<hypervisor>, UPDRAFT_VM_IMAGE, UPDRAFT_VM_CALLBACK and UPDRAFT_VM_CALLS");
        }

        test::TempDir dir;
        const std::string tool = DiskImage::defaultTool(), seed = dir.path() + "/user-data";
        const auto exec = VmHost::processExec(600000, {}, true);
        std::map<std::string, std::function<std::unique_ptr<VmHost>()>> hosts;
        hosts["qemu"] = [&]
        {
            return std::make_unique<QemuHost>(QemuHost::defaultFolder(), tool, exec);
        };

        hosts["utm"] = [&]
        {
            return std::make_unique<UtmHost>(exec);
        };

        hosts["virtualbox"] = [&]
        {
            return std::make_unique<VirtualBoxHost>(VirtualBoxHost::defaultTool(), exec);
        };

        hosts["libvirt"] = [&]
        {
            return std::make_unique<LibvirtHost>("/usr/bin/virsh", tool, exec);
        };

        hosts["fusion"] = [&]
        {
            const AgentConfig::Vms v;
            return std::make_unique<FusionHost>(v.vmcli, v.vmrun, exec);
        };

        REQUIRE(hosts.contains(hypervisor));
        const auto host = hosts.at(hypervisor)();
        REQUIRE(base::Fs::writeFileAtomic(seed, Text::replaceAll(kSeed, "CALLBACK", envValue("UPDRAFT_VM_CALLBACK"))));

        VmCreate c = request(dir.path(), hypervisor);
        const std::string tag = LibvirtHost::newUuid().substr(0, 6),
                          prefix = hypervisor == "fusion" ? "00:50:56:12:34:5" : "52:54:00:12:34:5";
        c.entry.name = "updraft-" + tag;
        c.entry.mac = prefix + "1";
        c.entry.spec->arch = VmRunner::nativeArch();
        c.entry.spec->diskGib = 6;

        c.network =
        {
            "nat",
            "shared",
            "user",
            {},
            {},
            "nat",
            {},
            "user"
        };

        c.disk = dir.path() + "/image." + host->diskFormat();
        c.bootDisk = dir.path() + "/seed.img";
        const auto problem =
            DiskImage(tool, exec).write(envValue("UPDRAFT_VM_IMAGE"), "qcow2", c.disk, host->diskFormat(), 6);
        REQUIRE_MESSAGE(problem.code.empty(), problem.detail);
        UPDRAFT_COMPARE(BootDisk::writeSeed(c.bootDisk, c.entry.name, seed), std::string());
        const VmCreated made = host->create(c);

        struct Gone
        {
            VmHost& host;
            std::string id;

            ~Gone()
            {
                if (!id.empty() && host.power(id) != VmPower::Unknown)
                {
                    (void)host.remove(id);
                }
            }
        } gone{ *host, made.id }, goneCopy{ *host, {} };

        REQUIRE_MESSAGE(made.code.empty(), made.error);
        const auto first = called(*host, made.id, tag, c.entry.mac, 1),
                   second = called(*host, made.id, tag, c.entry.mac, 2);
        UPDRAFT_COMPARE(first.at("name"), c.entry.name);
        UPDRAFT_COMPARE(second.at("uuid"), first.at("uuid")); // what tells a copy stays while a VM is the same
        REQUIRE(std::stoll(first.at("disk")) > (std::int64_t(4) << 30)); // grown from the image's 3 GiB

        VmCreate copy = c;
        copy.entry.name += "c";
        copy.entry.mac = prefix + "2";
        copy.entry.spec.reset();
        copy.disk.clear();
        UPDRAFT_COMPARE(BootDisk::writeSeed(copy.bootDisk, copy.entry.name, {}),
                        std::string()); // as the runner does for a copy of a VM cloud-init set up
        copy.sourceId = made.id;
        copy.sourceHasBootDisk = true;
        const VmCreated copied = host->create(copy);
        goneCopy.id = copied.id;
        REQUIRE_MESSAGE(copied.code.empty(), copied.error);
        const auto other = called(*host, copied.id, tag, copy.entry.mac, 1);

        if (first.at("uuid") == "none")
        {
            MESSAGE("this hypervisor gives a guest no hardware id, so an agent in it cannot tell that it is a copy");
        }
        else
        {
            REQUIRE(other.at("uuid") != first.at("uuid"));
        }

        UPDRAFT_COMPARE(other.at("name"), copy.entry.name);
        UPDRAFT_COMPARE(other.at("id"), first.at("id")); // which is why the agent looks at the hardware
    }

    static constexpr const char* kSeed = R"(#cloud-config
write_files:
  - path: /usr/local/sbin/hello
    permissions: "0755"
    content: |
      #!/usr/bin/python3
      import glob, os, shutil, socket, time, urllib.parse, urllib.request
      read = lambda f: open(f).read().strip() if os.path.exists(f) else "none"
      card = [f for f in glob.glob("/sys/class/net/*/address") if "/lo/" not in f][0]
      says = {"name": socket.gethostname(), "id": read("/etc/machine-id"), "uuid": read("/sys/class/dmi/id/product_uuid"), "mac": read(card), "dmi": os.path.isdir("/sys/class/dmi/id"), "virt": os.popen("systemd-detect-virt").read().strip(), "tree": os.path.isdir("/proc/device-tree"), "disk": shutil.disk_usage("/").total}
      os.sync()
      for _ in range(60):
          try:
              urllib.request.urlopen("CALLBACK/hello?" + urllib.parse.urlencode(says), timeout=5)
          except urllib.error.HTTPError:
              break
          except OSError:
              time.sleep(2)
  - path: /etc/systemd/system/hello.service
    content: |
      [Unit]
      After=cloud-init.service
      [Service]
      ExecStart=/usr/local/sbin/hello
      [Install]
      WantedBy=multi-user.target
runcmd:
  - systemctl enable --now hello.service
)";

    // Starts it, waits for its `nth` call and turns it off.
    static std::map<std::string, std::string> called(VmHost& host, const std::string& id, const std::string& tag,
                                                     const std::string& mac, int nth)
    {
        UPDRAFT_COMPARE(host.start(id), std::string());
        const std::string name = "updraft-" + tag, with = "mac=" + Text::replaceAll(mac, ":", "%3A");
        std::string line;

        for (int s = 0; s < 240 && line.empty(); ++s)
        {
            std::this_thread::sleep_for(std::chrono::seconds(1));

            int seen = 0;
            for (const std::string& l :
                 Text::split(base::Fs::readFile(envValue("UPDRAFT_VM_CALLS"), 1 << 22).value_or(""), '\n'))
            {
                if (Text::contains(l, with) && Text::contains(l, name) && ++seen == nth)
                {
                    line = l;
                }
            }
        }

        REQUIRE_MESSAGE(!line.empty(), ("the guest did not call: " + mac));
        MESSAGE(line);
        std::this_thread::sleep_for(std::chrono::seconds(3));
        UPDRAFT_COMPARE(host.stop(id), std::string());
        std::map<std::string, std::string> out;

        const std::size_t from = line.find('?') + 1;
        for (const std::string& pair : Text::split(line.substr(from, line.find(' ', from) - from), '&'))
        {
            out[pair.substr(0, pair.find('='))] = pair.substr(pair.find('=') + 1);
        }

        return out;
    }

    void aRealTart()
    {
        if (!asked("UPDRAFT_TART_TESTS", "and UPDRAFT_VM_LOADER on a Mac with Tart"))
        {
            return;
        }

        REQUIRE_MESSAGE(!envValue("UPDRAFT_VM_LOADER").empty(),
                        "Apple's firmware powers off a VM with nothing to boot: see vm_wait_loader.c");
        test::TempDir dir; // Tart's folder too, so the owner's VMs are not touched
        const std::string home = dir.path() + "/tart";
        TartHost host(base::Process::findExecutable("tart"), home,
                      VmHost::processExec(120000, {}, false, TartHost::variables(home)), TartHost::processLaunch(home));
        aRealLife(host, request(dir.path(), "tart"), dir.path(), false);

        VmCreate c = request(dir.path(), "tart"); // a stopped VM is a template
        c.entry.name = "updraft-test-template";
        c.entry.spec->arch = VmRunner::nativeArch();
        c.bootDisk.clear();
        const VmCreated plain = host.create(c);
        REQUIRE_MESSAGE(plain.code.empty(), plain.error);
        VmCreate copy = c;
        copy.entry.name = "updraft-test-copy";
        copy.entry.mac = "52:54:00:12:34:57";
        copy.entry.spec.reset();
        copy.templateRef = c.entry.name;
        const VmCreated copied = host.create(copy);
        REQUIRE_MESSAGE(copied.code.empty(), copied.error);
        UPDRAFT_COMPARE(copied.mac, copy.entry.mac);
        REQUIRE(Text::contains(host.start(copied.id), "did not stay running")); // it has nothing to boot
        UPDRAFT_COMPARE(host.remove(copied.id), std::string());
        REQUIRE((host.power(plain.id) == VmPower::Stopped));
        UPDRAFT_COMPARE(host.remove(plain.id), std::string());
    }

    void aRealVirtualBox()
    {
        if (!asked("UPDRAFT_VIRTUALBOX_TESTS", "where VirtualBox is installed"))
        {
            return;
        }

        test::TempDir dir;
        VirtualBoxHost host(VirtualBoxHost::defaultTool(), VmHost::processExec(120000, {}, true));
        aRealLife(host, request(dir.path(), "virtualbox"), dir.path(), true);
    }

    void aRealLibvirtSession()
    {
        const char* on = std::getenv("UPDRAFT_LIBVIRT_TESTS");
        if (!on || std::string(on) != "1")
        {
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
        UPDRAFT_COMPARE(host.revertTo(made.id, "off"), std::string()); // the saved memory goes with it
        REQUIRE((host.power(made.id) == VmPower::Stopped));
        UPDRAFT_COMPARE(host.deleteSnapshot(made.id, "off"), std::string());
        UPDRAFT_COMPARE(host.snapshots(made.id, nullptr).value_or(std::vector<std::string>{}),
                        std::vector<std::string>{ "on" });
        UPDRAFT_COMPARE(host.start(made.id), std::string());
        UPDRAFT_COMPARE(host.suspend(made.id), std::string());
        REQUIRE((host.power(made.id) == VmPower::Suspended));
        UPDRAFT_COMPARE(host.resume(made.id), std::string());
        UPDRAFT_COMPARE(host.stop(made.id), std::string());
        REQUIRE((host.power(made.id) == VmPower::Stopped));

        VmCreate copy = c; // from the one just made, and from one without a boot disk
        copy.entry.name += "-copy";
        copy.entry.mac = "52:54:00:12:34:57";
        copy.entry.spec.reset();
        copy.templateRef = made.id;
        const VmCreated withoutIt = host.create(copy); // the original's boot disk stays behind
        REQUIRE_MESSAGE(withoutIt.code.empty(), withoutIt.error);
        UPDRAFT_COMPARE(host.remove(withoutIt.id), std::string());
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
UPDRAFT_CASE(TstVmHosts, libvirtCopiesItsOwn)
UPDRAFT_CASE(TstVmHosts, othersCopyTheirOwn)
UPDRAFT_CASE(TstVmHosts, saysWhatACopyTakes)
UPDRAFT_CASE(TstVmHosts, theyListTheirVms)
UPDRAFT_CASE(TstVmHosts, aStrangersCopySharesNothing)
UPDRAFT_CASE(TstVmHosts, hyperVMakesAndDeletes)
UPDRAFT_CASE(TstVmHosts, hyperVFailures)
UPDRAFT_CASE(TstVmHosts, hyperVScriptsAreSound)
UPDRAFT_CASE(TstVmHosts, tartMakesStartsAndDeletes)
UPDRAFT_CASE(TstVmHosts, tartKnowsItsOwnVm)
UPDRAFT_CASE(TstVmHosts, tartCopiesATemplate)
UPDRAFT_CASE(TstVmHosts, tartFailures)
UPDRAFT_CASE(TstVmHosts, virtualBoxMakesAndDeletes)
UPDRAFT_CASE(TstVmHosts, virtualBoxFailures)
UPDRAFT_CASE(TstVmHosts, virtualBoxCopiesATemplateAndReadsAnswers)
UPDRAFT_CASE(TstVmHosts, theRunnerKnowsThem)
UPDRAFT_CASE(TstVmHosts, libvirtSnapshotsKeepTheBootVariables)
UPDRAFT_CASE(TstVmHosts, anOldLibvirtMakesVmsWithoutSnapshots)
UPDRAFT_CASE(TstVmHosts, picturesAreForTheOwnersOwnVms)
UPDRAFT_CASE(TstVmHosts, aRealFusion)
UPDRAFT_CASE(TstVmHosts, aRealLibvirtSession)
UPDRAFT_CASE(TstVmHosts, aRealUtm)
UPDRAFT_CASE(TstVmHosts, aRealImage)
UPDRAFT_CASE(TstVmHosts, aRealTart)
UPDRAFT_CASE(TstVmHosts, aRealVirtualBox)
