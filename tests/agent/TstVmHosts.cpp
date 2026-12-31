// libvirt, Hyper-V, Tart and VirtualBox: what their tools are told, how their answers are read, and whose files are
// removed. A stand-in plays the tools; with UPDRAFT_LIBVIRT_TESTS=1, UPDRAFT_TART_TESTS=1 or
// UPDRAFT_VIRTUALBOX_TESTS=1 one case makes, runs and deletes a real VM there.
#include "HyperV.h"
#include "Libvirt.h"
#include "support/TempDir.h"
#include "support/Test.h"
#include "support/TestLoop.h"
#include "Tart.h"
#include "updraft/agent_work/VmRunner.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Platform.h"
#include "updraft/base/Text.h"
#include "updraft/vm_hosts/BootDisk.h"
#include "updraft/vm_hosts/DiskImage.h"
#include "updraft/vm_hosts/FusionHost.h"
#include "updraft/vm_hosts/HyperVHost.h"
#include "updraft/vm_hosts/LibvirtHost.h"
#include "updraft/vm_hosts/LibvirtXml.h"
#include "updraft/vm_hosts/QemuHost.h"
#include "updraft/vm_hosts/TartHost.h"
#include "updraft/vm_hosts/UtmHost.h"
#include "updraft/vm_hosts/VirtualBoxHost.h"
#include "updraft/vm_hosts/VmFolder.h"
#include "updraft/vm_hosts/VmHosts.h"
#include "VirtualBox.h"

#include <cstdlib>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <thread>
#include <tuple>
#include <vector>

using namespace updraft;
using namespace updraft::agent;
using namespace updraft::vm_hosts;
using base::Text;

namespace
{

VmCreate request(const std::string& dir, const std::string& hypervisor)
{
    VmCreate order;
    order.entry.name = "lab01";
    order.entry.hypervisor = hypervisor;
    order.entry.mac = "52:54:00:12:34:56";
    order.entry.network = "lab";
    order.entry.spec = fleet::VmSpec{};
    order.dir = dir;
    order.network.places["libvirt"] = "bridge:virbr0";
    order.network.places["hyperv"] = "Lab Switch";
    order.network.places["tart"] = "shared";
    order.network.places["virtualbox"] = "nat";

    return order;
}

}

class TstVmHosts
{
public:
    // Commands and the console name the hypervisors in a library that knows none of the classes.
    void everyNameHasItsClass()
    {
        std::vector<std::string> names;

        for (const VmHostKind& kind : VmHosts::all())
        {
            names.emplace_back(kind.name);
            REQUIRE(VmHosts::real(kind.name, {}));
            REQUIRE_MESSAGE(!kind.validNetwork("a\nb"), kind.name);
        }

        REQUIRE(names == std::vector<std::string>(fleet::Vms::hypervisors().begin(), fleet::Vms::hypervisors().end()));
        REQUIRE(!VmHosts::real("other", {}));
    }

    void networksOfAMac()
    {
        for (const char* good : { "nat", "hostonly", "bridged", "vmnet8", "vmnet123" })
        {
            REQUIRE_MESSAGE(FusionHost::validNetwork(good), good);
        }

        for (const char* bad : { "", "vmnet", "vmnet1234", "vmnetx", "shared" })
        {
            REQUIRE_MESSAGE(!FusionHost::validNetwork(bad), bad);
        }

        REQUIRE(
            (UtmHost::validNetwork("shared") && UtmHost::validNetwork("host") && UtmHost::validNetwork("bridged:en0")));

        for (const char* bad : { "", "bridged:", "bridged:a b", "bridged:abcdefghijklmnop", "nat", "en0" })
        {
            REQUIRE_MESSAGE(!UtmHost::validNetwork(bad), bad);
        }
    }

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
        Libvirt libvirt;
        VmCreate order = request(dir.path(), "libvirt");
        order.bootDisk = dir.path() + "/b.img";

        REQUIRE(base::Fs::writeFileAtomic(order.bootDisk, "fat"));

        const VmCreated made = libvirt.host.create(order);

        REQUIRE_MESSAGE(made.code.empty(), made.error);
        UPDRAFT_COMPARE(made.id.size(), std::size_t(36));
        UPDRAFT_COMPARE(made.mac, order.entry.mac);

        const std::string folder = VmFolder::path(dir.path(), "lab01");

        REQUIRE(libvirt.called("qemu-img create -q -f qcow2 " + folder + "/disk.qcow2 20G"));

        for (const char* part :
             {
                 "<domain type=\"kvm\">", "<name>lab01</name>", "<memory unit=\"MiB\">2048</memory>", "<vcpu>2</vcpu>",
                 "<os firmware=\"efi\">", "arch=\"aarch64\" machine=\"virt\"", "<source bridge=\"virbr0\" />",
                 "enabled=\"no\" name=\"secure-boot\"", "/boot.qcow2\" />", "org.qemu.guest_agent.0"
             })
        {
            REQUIRE_MESSAGE(Text::contains(libvirt.defined, part), part);
        }

        REQUIRE((Text::contains(libvirt.defined, "vnc") &&
                 Text::contains(libvirt.defined, "<listen type=\"socket\" />"))); // for pictures; no port

        // a name in use, and a folder that is there, are left alone
        UPDRAFT_COMPARE(libvirt.host.create(order).code, std::string("exists"));

        VmCreate taken = order;
        taken.entry.name = "other";

        UPDRAFT_COMPARE(libvirt.host.create(taken).code, std::string("exists"));

        libvirt.state = "running";
        libvirt.calls.clear();
        UPDRAFT_COMPARE(libvirt.host.remove(made.id), std::string());
        REQUIRE(libvirt.called("destroy " + made.id));
        REQUIRE(libvirt.called("undefine " + made.id + " --managed-save --snapshots-metadata --nvram"));
        REQUIRE(!base::Fs::existsAny(folder));
    }

    void libvirtFailuresLeaveNothing()
    {
        test::TempDir dir;
        const VmCreate order = request(dir.path(), "libvirt");

        for (const char* what : { "list", "create", "define" })
        {
            Libvirt libvirt;
            libvirt.failing = what;
            const VmCreated made = libvirt.host.create(order);

            UPDRAFT_COMPARE(made.code, std::string("tool"));
            REQUIRE_MESSAGE(Text::contains(made.error, "it broke"), made.error);
            REQUIRE(made.id.empty());
            REQUIRE(!base::Fs::existsAny(VmFolder::path(dir.path(), "lab01")));
        }

        Libvirt libvirt;
        const VmCreated made = libvirt.host.create(order);
        libvirt.failing = "undefine";

        REQUIRE(Text::contains(libvirt.host.remove(made.id), "it broke"));
        REQUIRE(base::Fs::existsAny(VmFolder::path(dir.path(), "lab01"))); // still its VM

        for (const auto& [failing, state] : std::map<std::string, std::string>
        {
            { "destroy", "running" },
            { "domstate", "running" },
            { "", "something new" }
        })
        {
            libvirt.failing = failing;
            libvirt.state = state;
            libvirt.calls.clear();
            REQUIRE(!libvirt.host.remove(made.id).empty());
            REQUIRE(!libvirt.called("undefine"));
            REQUIRE(base::Fs::existsAny(VmFolder::path(dir.path(), "lab01")));
        }

        libvirt.state = "shut off";

        // someone moved the disk elsewhere: that folder is not the agent's
        libvirt.failing.clear();
        libvirt.defined = Text::replaceAll(libvirt.defined, VmFolder::path(dir.path(), "lab01"), dir.path());
        REQUIRE(Text::contains(libvirt.host.remove(made.id), "its files stay"));
        REQUIRE(base::Fs::existsAny(dir.path()));
    }

    void libvirtStatesAndWords()
    {
        Libvirt libvirt;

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
            libvirt.state = state;
            libvirt.saved = saved;
            REQUIRE_MESSAGE((libvirt.host.power("u") == power), (state + "/" + saved));
        }

        libvirt.calls.clear();
        REQUIRE((libvirt.host.start("u").empty() && libvirt.host.stop("u").empty() &&
                 libvirt.host.suspend("u").empty() && libvirt.host.resume("u").empty()));
        UPDRAFT_COMPARE(libvirt.calls,
                        (std::vector<std::string>{ "start u", "destroy u", "managedsave u", "start u" }));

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
        VmCreate order = request("/d", "libvirt");
        order.entry.spec->arch = "amd64";
        order.entry.spec->guest = "windows";
        order.network.places["libvirt"] = "user";
        const std::string windows = LibvirtXml::domain(order, { "u", "/d/<&\"'.qcow2", {}, false });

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
        Libvirt libvirt;
        VmCreate order = request(dir.path(), "libvirt");

        order.entry.spec.reset();
        order.templateRef = "base";
        libvirt.templates["base"] =
            "<domain type='kvm'><name>base</name><uuid>9e2f6c1a-77d0-4b3e-8a55-0c4d1be2f903</uuid><title>Mine</title><memory unit='KiB'>4194304</memory>"
            "<os firmware='efi'><type arch='x86_64' machine='q35'>hvm</type><nvram>/home/me/base_VARS.fd</nvram><boot dev='hd'/><boot dev='cdrom'/></os><devices>"
            "<disk type='file' device='disk'><source file='/home/me/base.qcow2'/><target dev='sda' bus='sata'/><boot order='1'/></disk>"
            "<disk type='file' device='cdrom'><source file='/home/me/x.iso'/><target dev='sdb' bus='sata'/></disk>"
            "<interface type='user'><mac address='52:54:00:AA:AA:AA'/><model type='e1000e'/></interface><interface type='user'><mac address='52:54:00:BB:BB:BB'/></interface>"
            "<channel type='unix'><source mode='bind' path='/run/base.sock'/><target type='virtio' name='org.qemu.guest_agent.0'/></channel></devices></domain>";

        const VmCreated made = libvirt.host.create(order);

        REQUIRE_MESSAGE(made.code.empty(), made.error);
        UPDRAFT_COMPARE(made.mac, order.entry.mac);
        REQUIRE(libvirt.called("qemu-img convert -O qcow2 /home/me/base.qcow2 " + VmFolder::path(dir.path(), "lab01") +
                               "/disk.qcow2"));

        for (const char* gone : { "/home/me", "base", "9e2f6c1a", "Mine", "cdrom", "AA:AA", "BB:BB", "<boot dev" })
        {
            REQUIRE_MESSAGE(!Text::contains(libvirt.defined, gone), gone);
        }

        for (const char* kept : { "4194304", "bus=\"sata\"", "guest_agent", "e1000e" })
        {
            REQUIRE_MESSAGE(Text::contains(libvirt.defined, kept), kept);
        }

        order.entry.name = "lab02";
        libvirt.state = "running";
        REQUIRE(Text::contains(libvirt.host.create(order).error, "must be shut off"));
        libvirt.state = "shut off";
        libvirt.templates["base"] = Text::replaceAll(libvirt.templates["base"], "cdrom'>", "disk'>");
        REQUIRE(Text::contains(libvirt.host.create(order).error, "more than one hard disk"));
        REQUIRE(!base::Fs::existsAny(VmFolder::path(dir.path(), "lab02")));
    }

    // A copy of the agent's own VM: its iPXE disk stays behind, its boot entries come along.
    void libvirtCopiesItsOwn()
    {
        test::TempDir dir;
        Libvirt libvirt;
        libvirt.uefi = true;
        const std::string own = VmFolder::path(dir.path(), "first");
        const std::string vars = own + "/nvram.qcow2";
        const std::string boot = own + "/boot.qcow2";

        REQUIRE((base::Fs::makeDirs(own) && VmFolder::mark(own, "u-first") && base::Fs::writeFileAtomic(vars, "v")));
        libvirt.templates["u-first"] =
            "<domain type='kvm'><name>first</name><uuid>u-first</uuid><os firmware='efi'><type>hvm</type><nvram format='qcow2'>" +
            vars +
            "</nvram></os><devices>"
            "<disk type='file' device='disk'><source file='" +
            own +
            "/disk.qcow2'/><target dev='vda' bus='virtio'/></disk>"
            "<disk type='file' device='disk'><source file='" +
            boot + "'/><target dev='vdb' bus='virtio'/></disk></devices></domain>";

        VmCreate order = request(dir.path(), "libvirt");

        order.entry.spec.reset();
        order.sourceId = "u-first";

        const VmCreated made = libvirt.host.create(order);

        REQUIRE_MESSAGE(made.code.empty(), made.error);

        const std::string to = VmFolder::path(dir.path(), "lab01");

        REQUIRE(libvirt.called("qemu-img convert -O qcow2 " + own + "/disk.qcow2 " + to + "/disk.qcow2"));
        REQUIRE(libvirt.called("qemu-img convert -f qcow2 -O qcow2 " + vars + " " + to + "/nvram.qcow2"));
        REQUIRE_MESSAGE(Text::contains(libvirt.defined, to + "/nvram.qcow2"), libvirt.defined);
        REQUIRE_MESSAGE(Text::contains(libvirt.defined, "dev=\"vda\""), libvirt.defined);
        REQUIRE_MESSAGE(!Text::contains(libvirt.defined, own), libvirt.defined);

        // somebody's own disk of that name is not the agent's to leave out
        REQUIRE(base::Fs::removeTree(own));
        order.entry.name = "lab02";
        REQUIRE(Text::contains(libvirt.host.create(order).error, "more than one hard disk"));
        libvirt.info = R"({"actual-size":1000,"virtual-size":4294967296})";
        libvirt.templates["one"] =
            "<domain><devices><disk type='file' device='disk'><driver type='qcow2'/><source file='/d/a.qcow2'/></disk></devices></domain>";
        UPDRAFT_COMPARE(libvirt.host.source("one").diskBytes, std::int64_t(4294967296));
    }

    void othersCopyTheirOwn()
    {
        test::TempDir dir;

        {
            HyperV v;
            VmCreate order = request(dir.path(), "hyperv");

            order.entry.spec.reset();
            order.sourceId = "6f1c";
            v.out = "id 7a\r\nmac 525400123456\r\n";
            UPDRAFT_COMPARE(v.host.create(order).id, std::string("7a"));
            UPDRAFT_COMPARE(v.value("SOURCE"), std::string("6f1c"));
            UPDRAFT_COMPARE(v.value("TEMPLATE"), std::string());
        }

        {
            Tart tart;
            VmCreate order = request({}, "tart");

            order.entry.spec.reset();
            tart.vms["first"] = {};
            REQUIRE((base::Fs::makeDirs(tart.folder("first")) && VmFolder::mark(tart.folder("first"), "m1")));
            order.sourceId = "first:m1";

            const VmCreated made = tart.host.create(order);

            REQUIRE_MESSAGE(made.code.empty(), made.error);
            REQUIRE(tart.called("clone first lab01"));
            order.entry.name = "lab02";
            order.sourceId = "first:another"; // the name is somebody else's VM now
            REQUIRE(Text::contains(tart.host.create(order).error, "not the one this agent made"));
            REQUIRE(!tart.called("clone first lab02"));
        }

        VirtualBox box;
        VmCreate order = request(dir.path(), "virtualbox");
        order.entry.name = "box02";

        order.entry.spec.reset();
        order.sourceId = "u-first";

        box.vms["u-first"] =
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

        box.copied = { "\"SATA-1-0\"", dir.path() + "/box02/boot.vdi" };

        const VmCreated made = box.host.create(order);

        REQUIRE_MESSAGE(made.code.empty(), made.error);

        const auto called = [&](const std::string& start)
        {
            const auto matches = [&](const auto& a)
            {
                return Text::join(a, " ").starts_with(start);
            };

            return std::ranges::any_of(box.calls, matches);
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
        std::string why;
        std::string said;
        int code = 0;

        const VmHost::Exec exec = [&](const std::string&, const std::vector<std::string>&)
        {
            return Libvirt::answer(said, code, code ? "no\n" : "");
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

        const auto pause = [](int) {};
        VirtualBoxHost box("/v/VBoxManage", exec, exec, pause);

        said = "\"Win \"7\" {x}\" {0c0c0c0c-1111-2222-3333-444444444444}\n<inaccessible>\n";
        UPDRAFT_COMPARE(show(box), std::string("Win \"7\" {x}|0c0c0c0c-1111-2222-3333-444444444444||0\n"));

        LibvirtHost virt("/l/virsh", "/l/qemu-img", exec);

        said = "lab01\nMy VM\n--all\n\n";
        UPDRAFT_COMPARE(show(virt), std::string("lab01|lab01||0\nMy VM|My VM||0\n"));

        const auto run = [&](const std::string&, const HyperVHost::Values&)
        {
            return Libvirt::answer(said, code);
        };

        HyperVHost hyperv(run);

        said = "vm 1111-2222 Off Windows 11\r\nvm 3333 Saved b\r\nnoise\r\n";
        UPDRAFT_COMPARE(show(hyperv), std::string("Windows 11||1111-2222|1\nb||3333|2\n"));
        code = 1;

        for (VmHost* h : std::initializer_list<VmHost*>{ &utm, &box, &virt, &hyperv })
        {
            why.clear();
            REQUIRE((!h->others(&why) && !why.empty()));
        }

        Tart tart;
        tart.vms["mine"] = {};

        UPDRAFT_COMPARE(show(tart.host), std::string("mine|mine||1\n"));

        test::TempDir home;
        const std::string vms = home.path() + "/Virtual Machines.localized/";
        const std::string listed = home.path() + "/elsewhere/a.vmx";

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
        VirtualBox box;

        box.vms["Windows 11"] =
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

        box.copied = { "SharedFolderNameMachineMapping1", "home" };

        VmCreate order = request(dir.path(), "virtualbox");

        order.entry.spec.reset();
        order.entry.fromVm = order.templateRef = "Windows 11";

        const VmCreated made = box.host.create(order);

        REQUIRE_MESSAGE(made.code.empty(), made.error);
        UPDRAFT_COMPARE(box.line("sharedfolder"), "sharedfolder remove " + made.id + " --name home");
    }

    void hyperVMakesAndDeletes()
    {
        test::TempDir dir;
        HyperV v;
        const VmCreate order = request(dir.path(), "hyperv");
        const std::string folder = VmFolder::path(dir.path(), "lab01");
        v.out = "id 6f1c\r\nmac 525400123456\r\n";
        const VmCreated made = v.host.create(order);

        REQUIRE_MESSAGE(made.code.empty(), made.error);
        UPDRAFT_COMPARE(made.id, std::string("6f1c"));
        UPDRAFT_COMPARE(made.mac, order.entry.mac);
        UPDRAFT_COMPARE(v.value("SWITCH"), std::string("Lab Switch"));
        UPDRAFT_COMPARE(v.value("GIB"), std::string("20"));
        UPDRAFT_COMPARE(v.value("TEMPLATE"), std::string());

        for (const char* value : { "lab01", "Lab Switch", "52:54" })
        {
            REQUIRE(!Text::contains(v.script, value)); // never script text
        }

        UPDRAFT_COMPARE(v.host.create(order).code, std::string("exists"));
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
        const VmCreate order = request(dir.path(), "hyperv");
        v.out = "exists\r\n";

        UPDRAFT_COMPARE(v.host.create(order).code, std::string("exists"));
        v.out.clear();
        UPDRAFT_COMPARE(v.host.create(order).code, std::string("tool"));
        v.code = 1;
        REQUIRE(Text::contains(v.host.create(order).error, "no switch"));
        REQUIRE(!base::Fs::existsAny(VmFolder::path(dir.path(), "lab01")));

        // half made: it is the agent's, so it can be deleted
        v.out = "id 6f1c\r\n";

        const VmCreated half = v.host.create(order);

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

    // Windows' own PowerShell reads the scripts without an error, and a value arrives as it was sent, never run as
    // code.
    void hyperVScriptsAreSound()
    {
#ifndef _WIN32
        UPDRAFT_SKIP("needs Windows PowerShell");
#endif

        const auto run = HyperVHost::powerShell(base::Platform::powerShell());

        const std::string parse =
            "$e = $null\n$t = [System.Management.Automation.PSParser]::Tokenize($env:UPDRAFT_VM_SCRIPT, [ref]$e)\n'errors ' + $e.Count\n'tokens ' + ($t.Count -gt 5)";
        for (const char* script :
        {
            HyperVHost::kCreate, HyperVHost::kStart, HyperVHost::kStop, HyperVHost::kSuspend, HyperVHost::kDelete,
            HyperVHost::kPower, HyperVHost::kLook
        })
        {
            const auto result = run(parse, { { "SCRIPT", script } });

            REQUIRE_MESSAGE(result.ok(), result.errorOutput);
            REQUIRE_MESSAGE((Text::contains(result.output, "errors 0") && Text::contains(result.output, "tokens True")),
                            result.output);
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
        Tart tart;
        VmCreate order = request("/unused", "tart");
        order.bootDisk = tart.home.path() + "/b.img";

        REQUIRE(base::Fs::writeFileAtomic(order.bootDisk, "fat"));

        const VmCreated made = tart.host.create(order);

        REQUIRE_MESSAGE(made.code.empty(), made.error);
        UPDRAFT_COMPARE(made.mac, order.entry.mac);
        REQUIRE(made.id.starts_with("lab01:"));
        REQUIRE(tart.called("create lab01 --linux --disk-size 22")); // 20 GiB in Tart's units
        REQUIRE(tart.called("set lab01 --mac 52:54:00:12:34:56 --cpu 2 --memory 2048"));
        UPDRAFT_COMPARE(tart.host.create(order).code, std::string("exists"));

        UPDRAFT_COMPARE(tart.host.start(made.id), std::string());

        const std::vector<std::string> run
        {
            "run", "lab01", "--no-graphics", "--no-audio", "--no-clipboard",
            "--disk=" + tart.folder("lab01") + "/updraft-boot.img:ro"
        };

        UPDRAFT_COMPARE(tart.launched, run);
        REQUIRE((tart.host.power(made.id) == VmPower::Running));
        tart.launched.clear();
        UPDRAFT_COMPARE(tart.host.start(made.id), std::string()); // it runs: not a second time
        REQUIRE(tart.launched.empty());
        tart.calls.clear();
        REQUIRE(!tart.host.suspend(made.id).empty()); // it would end the VM
        REQUIRE(tart.calls.empty());
        UPDRAFT_COMPARE(tart.host.stop(made.id), std::string());
        UPDRAFT_COMPARE(tart.host.resume(made.id), std::string());
        UPDRAFT_COMPARE(tart.launched, run); // the same network and disks again
        UPDRAFT_COMPARE(tart.host.remove(made.id), std::string());
        REQUIRE(
            (tart.called("stop lab01") && tart.called("delete lab01") && !base::Fs::existsAny(tart.folder("lab01"))));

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
        Tart tart;
        const VmCreated made = tart.host.create(request("/unused", "tart"));

        REQUIRE(base::Fs::removeTree(tart.folder("lab01")));
        REQUIRE(base::Fs::makeDirs(tart.folder("lab01")));
        tart.calls.clear();

        for (const std::string& id :
             { made.id, std::string("lab01"), std::string("lab01:"), std::string("../lab01:x"), std::string() })
        {
            REQUIRE(!tart.host.start(id).empty());
            REQUIRE(!tart.host.stop(id).empty());
            REQUIRE(!tart.host.remove(id).empty());
            REQUIRE((tart.host.power(id) == VmPower::Unknown));
        }

        REQUIRE((tart.calls.empty() && tart.launched.empty()));
    }

    void tartCopiesATemplate()
    {
        Tart tart;
        tart.vms["base"] = {};
        tart.vms["busy"] = { "running", "aa:aa:aa:aa:aa:ab" };
        tart.vms["asleep"] = { "suspended", "aa:aa:aa:aa:aa:ac" };
        VmCreate order = request("/unused", "tart");

        order.entry.spec.reset();

        for (const char* bad : { "busy", "asleep", "ghcr.io/someone/image:latest", "gone" })
        {
            // an unknown one would be fetched
            order.templateRef = bad;
            UPDRAFT_COMPARE(tart.host.create(order).code, std::string("tool"));
        }

        REQUIRE(!tart.called("clone"));
        order.templateRef = "base";

        const VmCreated made = tart.host.create(order);

        REQUIRE_MESSAGE(made.code.empty(), made.error);
        UPDRAFT_COMPARE(made.mac, order.entry.mac);
        REQUIRE(tart.called("clone base lab01"));

        const auto env = TartHost::variables("/h");

        const auto matches = [](const auto& e)
        {
            return e.first == "TART_NO_AUTO_PRUNE";
        };

        REQUIRE(std::ranges::any_of(env, matches));
    }

    void tartFailures()
    {
        for (const char* what : { "list", "create" })
        {
            Tart tart;
            tart.failing = what;
            const VmCreated made = tart.host.create(request("/unused", "tart"));

            UPDRAFT_COMPARE(made.code, std::string("tool"));
            REQUIRE(made.id.empty());
            REQUIRE_MESSAGE((Text::contains(made.error, "broke") && !Text::contains(made.error, tart.home.path())),
                            made.error);
        }

        Tart half; // made, then not set up: it is the agent's, so it can be deleted
        half.failing = "set";
        const VmCreated made = half.host.create(request("/unused", "tart"));

        UPDRAFT_COMPARE(made.code, std::string("tool"));
        UPDRAFT_COMPARE(half.host.remove(made.id), std::string());

        Tart tart;
        const std::string id = tart.host.create(request("/unused", "tart")).id;
        tart.says = "starting\nThe number of VMs exceeds the system limit\n";
        tart.states = { "stopped", "stopped", "running", "running", "stopped" }; // it held the lock, then gave up

        REQUIRE_MESSAGE(Text::contains(tart.host.start(id), "exceeds the system limit"), tart.host.start(id));
        tart.states = { "stopped" };
        REQUIRE(!tart.host.start(id).empty());
        tart.states = { "stopped", "stopped", "running" };
        tart.macAfterRun = "aa:bb:cc:00:00:02";
        REQUIRE(Text::contains(tart.host.start(id), "another MAC"));
        tart.failing = "get";
        tart.calls.clear();
        REQUIRE(!tart.host.remove(id).empty()); // not known what it is doing
        REQUIRE(!tart.called("delete"));
    }

    void virtualBoxMakesAndDeletes()
    {
        test::TempDir dir;
        VirtualBox box;
        VmCreate order = request(dir.path(), "virtualbox");
        order.entry.mac = "08:00:27:12:34:ab";
        order.bootDisk = dir.path() + "/b.img";
        order.network.places["virtualbox"] = "bridged:en0: Wi-Fi";
        const VmCreated made = box.host.create(order);

        REQUIRE_MESSAGE(made.code.empty(), made.error);
        UPDRAFT_COMPARE(made.mac, order.entry.mac);

        const std::string folder = VmFolder::path(dir.path(), "lab01");

        UPDRAFT_COMPARE(box.line("createvm"), "createvm --name lab01 --basefolder " + dir.path() + " --uuid " +
                                                  made.id +
                                                  " --ostype Debian_arm64 --register --platform-architecture arm");

        for (const char* part :
             {
                 "--memory 2048", "--cpus 2", "--firmware efi",
                 "--nic1 bridged --bridge-adapter1 en0: Wi-Fi --mac-address1 0800271234ab", "--chipset armv8virtual"
             })
        {
            REQUIRE_MESSAGE(Text::contains(box.line("modifyvm"), part), box.line("modifyvm"));
        }

        UPDRAFT_COMPARE(box.line("createmedium"),
                        "createmedium disk --filename " + folder + "/disk.vdi --size 20480 --format VDI");
        UPDRAFT_COMPARE(box.line("convertfromraw"),
                        "convertfromraw " + order.bootDisk + " " + folder + "/boot.vdi --format VDI");
        UPDRAFT_COMPARE(box.host.create(order).code, std::string("exists"));

        order.entry.spec->arch = "amd64";
        order.entry.name = "lab02";
        box.calls.clear();
        REQUIRE(box.host.create(order).code.empty());
        REQUIRE(!Text::contains(box.line("createvm"), "--platform-architecture"));
        REQUIRE(Text::contains(box.line("modifyvm"), "--ioapic on"));

        box.vms[made.id]["VMState"] = "running";
        box.locked = 2;
        box.calls.clear();
        UPDRAFT_COMPARE(box.host.remove(made.id), std::string());
        UPDRAFT_COMPARE(box.line("controlvm"), "controlvm " + made.id + " poweroff");
        UPDRAFT_COMPARE(box.line("unregistervm"), "unregistervm " + made.id + " --delete");
        UPDRAFT_COMPARE(box.pauses, 2);
        REQUIRE(!base::Fs::existsAny(folder));
    }

    void virtualBoxFailures()
    {
        test::TempDir dir;
        const VmCreate order = request(dir.path(), "virtualbox");
        const std::string folder = VmFolder::path(dir.path(), "lab01");
        VirtualBox none;
        none.failing = "createvm";

        UPDRAFT_COMPARE(none.host.create(order).code, std::string("tool"));
        REQUIRE(!base::Fs::existsAny(folder));

        VirtualBox box; // half made: the agent's, so it can be deleted
        box.failing = "storagectl";
        const VmCreated made = box.host.create(order);

        UPDRAFT_COMPARE(made.code, std::string("tool"));
        REQUIRE((Text::contains(made.error, "it broke") && !made.id.empty()));
        box.failing.clear();

        const auto refused = [&](const std::string& words)
        {
            box.calls.clear();
            REQUIRE(Text::contains(box.host.remove(made.id), words));
            REQUIRE((box.line("unregistervm").empty() && base::Fs::existsAny(folder)));
        };

        box.vms[made.id]["\"SATA-1-0\""] = "/home/me/photos.vdi"; // --delete would take it along
        refused("outside its own folder");
        box.vms[made.id]["\"SATA-1-0\""] = "/home/me/x.iso";
        box.vms[made.id]["VMState"] = "restoring";
        refused("did not say clearly");
        box.vms[made.id]["VMState"] = "poweroff";
        box.vms[made.id]["CfgFile"] = dir.path() + "/x.vbox";
        refused("not marked");
        box.vms[made.id]["CfgFile"] = folder + "/x.vbox";
        UPDRAFT_COMPARE(box.host.remove(made.id), std::string());
        REQUIRE(!box.host.remove(made.id).empty());
    }

    void virtualBoxCopiesATemplateAndReadsAnswers()
    {
        test::TempDir dir;
        VirtualBox box;
        VmCreate order = request(dir.path(), "virtualbox");

        order.entry.spec.reset();
        order.templateRef = "base";
        REQUIRE(Text::contains(box.host.create(order).error, "Could not find"));

        box.vms["base"] =
        {
            {
                "VMState",
                "saved"
            }
        };

        REQUIRE(Text::contains(box.host.create(order).error, "must be off"));

        box.vms["base"] =
        {
            {
                "VMState",
                "poweroff"
            }
        };

        const VmCreated made = box.host.create(order);

        REQUIRE_MESSAGE(made.code.empty(), made.error);
        UPDRAFT_COMPARE(made.mac, order.entry.mac);
        REQUIRE(Text::contains(box.line("modifyvm"), "--nic2 none"));

        box.calls.clear();
        box.locked = 2; // it was only just powered off
        REQUIRE((box.host.start("u").empty() && box.line("startvm") == "startvm u --type headless"));
        UPDRAFT_COMPARE(box.pauses, 2);
        box.locked = 1000;
        REQUIRE(Text::contains(box.host.start("u"), "locked"));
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
        vm_hosts::VmSettings config;
        config.enabled = true;
        config.hypervisors = { "libvirt", "hyperv" };
        config.networks["lab"].places["libvirt"] = "user";
        config.networks["both"].places["libvirt"] = "user";
        config.networks["both"].places["hyperv"] = "Lab Switch";
        VmRunner::Options options;
        options.config = config;
        VmRunner runner(
            test::TestLoop::loop(), options, {},
            R"([{"name":"lab09","hypervisor":"libvirt","id":"u"},{"name":"lab08","hypervisor":"hyperv","id":"g"},{"name":"lab07","hypervisor":"xen","id":"x"}])");

        UPDRAFT_COMPARE(runner.owned().size(), std::size_t(2));

        fleet::VmEntry entry = request("/d", "libvirt").entry;
        entry.boot = "disk";

        UPDRAFT_COMPARE(runner.refusal({ { entry } }), std::string());
        entry.hypervisor = "hyperv";
        UPDRAFT_COMPARE(runner.refusal({ { entry } }), std::string("network"));
        entry.network = "both";
        entry.spec->arch = VmRunner::nativeArch();
        UPDRAFT_COMPARE(runner.refusal({ { entry } }), std::string());
        entry.spec->arch = entry.spec->arch == "arm64" ? "amd64" : "arm64";
        UPDRAFT_COMPARE(runner.refusal({ { entry } }), std::string("arch"));

        fleet::VmEntry shot;
        shot.op = fleet::VmEntry::Op::Snapshot;
        shot.name = "lab09";

        UPDRAFT_COMPARE(runner.refusal({ { shot } }), std::string());
        options.config.maxSnapshots = 0;

        VmRunner none(
            test::TestLoop::loop(), options, {},
            R"([{"name":"lab09","hypervisor":"libvirt","id":"u"},{"name":"lab08","hypervisor":"hyperv","id":"g"}])");

        UPDRAFT_COMPARE(none.refusal({ { shot } }), std::string("snapshots-off"));
        shot.name = "lab08";
        shot.snapshot = "s";
        UPDRAFT_COMPARE(runner.refusal({ { shot } }), std::string("snapshots-unsupported"));
    }

    void libvirtSnapshotsKeepTheBootVariables()
    {
        test::TempDir dir;
        Libvirt libvirt;
        libvirt.uefi = true;
        const VmCreated made = libvirt.host.create(request(dir.path(), "libvirt"));

        REQUIRE_MESSAGE(made.code.empty(), made.error);

        const std::string vars = VmFolder::file(VmFolder::path(dir.path(), "lab01"), "nvram.qcow2");

        REQUIRE(libvirt.called("qemu-img convert -f raw -O qcow2 /fw/VARS.fd " + vars));
        REQUIRE(Text::contains(libvirt.defined, "format=\"qcow2\">" + vars + "</nvram>"));
        UPDRAFT_COMPARE(libvirt.host.snapshotsUnsupported(), std::string());
        UPDRAFT_COMPARE(libvirt.host.takeSnapshot(made.id, "before"), std::string());
        REQUIRE(libvirt.called("snapshot-create-as " + made.id + " --name before --atomic"));
        libvirt.snapshots = "before\nby hand\n\n";

        const auto names = libvirt.host.snapshots(made.id, nullptr);

        REQUIRE(names);
        UPDRAFT_COMPARE(*names, (std::vector<std::string>{ "before", "by hand" }));
        libvirt.info =
            R"({"actual-size":5000,"snapshots":[{"name":"before","vm-state-size":700},{"name":"by hand","vm-state-size":0}]})";

        const auto space = libvirt.host.space(made.id);

        REQUIRE((space && space->states && space->freeBytes > 0));
        UPDRAFT_COMPARE(space->states->at("before"), std::int64_t(700));
        UPDRAFT_COMPARE(space->memoryBytes, std::int64_t(2048) << 20);
        UPDRAFT_COMPARE(space->total(), std::int64_t(10000)); // the disk and the variables
        libvirt.info = "not json";
        REQUIRE(!libvirt.host.space(made.id));

        libvirt.saved =
            "yes"; // suspended: its memory would be missing from a snapshot, and must not start on older disks
        REQUIRE(Text::contains(libvirt.host.takeSnapshot(made.id, "later"), "suspended"));
        libvirt.calls.clear();
        UPDRAFT_COMPARE(libvirt.host.revertTo(made.id, "before"), std::string());
        REQUIRE(libvirt.called("managedsave-remove " + made.id));
        REQUIRE(libvirt.called("snapshot-revert " + made.id + " before"));
        libvirt.failing = "managedsave-remove";
        libvirt.calls.clear();
        REQUIRE(!libvirt.host.revertTo(made.id, "before").empty());
        REQUIRE(!libvirt.called("snapshot-revert"));
        libvirt.failing = "snapshot-list";

        std::string why;

        REQUIRE((!libvirt.host.snapshots(made.id, &why) && !why.empty()));
    }

    // One that cannot keep the variables in qcow2 still gets its VM, and says why it takes no snapshot.
    void anOldLibvirtMakesVmsWithoutSnapshots()
    {
        test::TempDir dir;
        Libvirt libvirt;
        libvirt.uefi = libvirt.old = true;
        const VmCreated made = libvirt.host.create(request(dir.path(), "libvirt"));

        REQUIRE_MESSAGE(made.code.empty(), made.error);
        REQUIRE(Text::contains(libvirt.defined, "/vars/lab01.fd</nvram>"));
        REQUIRE(!base::Fs::existsAny(VmFolder::file(VmFolder::path(dir.path(), "lab01"), "nvram.qcow2")));
        REQUIRE(Text::contains(libvirt.host.takeSnapshot(made.id, "before"), "not qcow2"));
        REQUIRE(!libvirt.called("snapshot-create-as"));
    }

    void picturesAreForTheOwnersOwnVms()
    {
        Libvirt libvirt;
        libvirt.state = "running";
        VmRunner::Options options;
        options.config.enabled = true;
        options.config.hypervisors = { "libvirt" };
        const auto dropHost = [](VmHost*) {};
        options.hosts["libvirt"] = std::shared_ptr<VmHost>(&libvirt.host, dropHost);

        const auto answerNothing = [](const std::string&, const std::vector<std::string>&)
        {
            return Libvirt::answer({});
        };

        options.hosts["utm"] = std::make_shared<UtmHost>(answerNothing);

        const std::string registry =
            R"([{"name":"lab01","hypervisor":"libvirt","id":"u-1"},{"name":"mac01","hypervisor":"utm","id":"u-2"}])";
        VmRunner::Picture job;

        UPDRAFT_COMPARE(VmRunner(test::TestLoop::loop(), options, {}, registry).picture("lab01", &job),
                        std::string("pictures-off"));
        options.config.pictures = true;

        VmRunner runner(test::TestLoop::loop(), options, {}, registry);

        UPDRAFT_COMPARE(runner.picture("other", &job), std::string("not-ours"));
        UPDRAFT_COMPARE(runner.picture("mac01", &job), std::string("hypervisor-off"));
        UPDRAFT_COMPARE(runner.picture("lab01", &job), std::string());

        std::string image;

        UPDRAFT_COMPARE(job(&image), std::string());
        UPDRAFT_COMPARE(image, libvirt.image);

        const std::string call = libvirt.calls.back();
        const std::string file = call.substr(call.find("--file ") + 7);

        REQUIRE(!base::Fs::existsAny(base::Fs::utf8(base::Fs::path(file).parent_path()))); // nothing stays
        libvirt.image = "<html>";
        REQUIRE(Text::contains(job(&image), "no picture"));
        libvirt.state = "shut off";
        UPDRAFT_COMPARE(job(&image), std::string("it is not running"));
        options.config.hypervisors.push_back("utm");
        UPDRAFT_COMPARE(VmRunner(test::TestLoop::loop(), options, {}, registry).picture("mac01", &job),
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
        VmCreate order = request(dir.path(), "fusion");
        order.entry.name = "updraft-test-" + LibvirtHost::newUuid().substr(0, 8);
        order.entry.mac = "00:50:56:00:12:34";
        order.entry.spec->arch = VmRunner::nativeArch();
        order.entry.spec->memoryMib = 512;
        order.entry.spec->diskGib = 4;
        order.network.places["fusion"] = "hostonly";
        order.bootDisk = dir.path() + "/b.img";

        REQUIRE(base::Fs::writeFileAtomic(order.bootDisk, std::string(1 << 20, '\0')));

        const VmCreated made = host.create(order);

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

        const std::string memory = order.entry.name + "-Snapshot2.vmem";

        const auto matches = [&](const auto& f)
        {
            return base::Fs::utf8(base::Fs::path(f.first).filename()) == memory && f.second > 0;
        };

        REQUIRE(std::ranges::any_of(after->files, matches));
        UPDRAFT_COMPARE(host.stop(made.id), std::string());
        UPDRAFT_COMPARE(host.revertTo(made.id, "on"), std::string());
        REQUIRE((host.power(made.id) == VmPower::Suspended)); // with its memory
        UPDRAFT_COMPARE(host.revertTo(made.id, "off"), std::string());
        REQUIRE((host.power(made.id) == VmPower::Stopped));
        UPDRAFT_COMPARE(host.deleteSnapshot(made.id, "on"), std::string());
        UPDRAFT_COMPARE(host.snapshots(made.id, nullptr).value_or(std::vector<std::string>{}),
                        std::vector<std::string>{ "off" });
        aRealCopy(host, made.id, order, "00:50:56:00:12:35", true);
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
        VmCreate order = request(dir.path(), "utm");
        order.network.places["utm"] = "shared";

        aRealLife(host, order, dir.path(), true);

        order.entry.name = "updraft-test-drives"; // the copy has the original's disk and not its boot disk
        order.entry.spec->arch = VmRunner::nativeArch();
        order.bootDisk = dir.path() + "/b.img";

        const VmCreated first = host.create(order);
        VmCreate copy = order;
        copy.entry.name += "-copy";
        copy.entry.mac = "52:54:00:12:34:59";

        copy.entry.spec.reset();
        copy.bootDisk.clear();
        copy.sourceId = first.id;
        copy.sourceHasBootDisk = true;

        const VmCreated second = host.create(copy);

        const auto drives = [](const std::string& id)
        {
            const auto processExec = VmHost::processExec(60000)(
                "/usr/bin/osascript",
                {
                    "-e", "tell application \"UTM\"", "-e",
                    "set cfg to configuration of virtual machine id \"" + id + "\"", "-e", "set all to drives of cfg",
                    "-e", "return count of all", "-e", "end tell"
                });

            return Text::trimmed(processExec.output);
        };

        const std::string had = drives(first.id);
        const std::string has = drives(second.id);

        for (const std::string& id : { first.id, second.id })
        {
            UPDRAFT_COMPARE(host.remove(id), std::string());
        }

        UPDRAFT_COMPARE(had, std::string("2"));
        UPDRAFT_COMPARE(has, std::string("1"));
    }

    // UPDRAFT_IMAGE_TESTS names the hypervisor, UPDRAFT_VM_IMAGE a Debian cloud image (.qcow2), UPDRAFT_VM_CALLBACK an
    // address of this computer that guests reach, and UPDRAFT_VM_CALLS the log of a web server there (python3 -m
    // http.server). The guest calls it each time it starts, with its name, ids and disk.
    void aRealImage()
    {
        const std::string hypervisor = envValue("UPDRAFT_IMAGE_TESTS");

        if (hypervisor.empty())
        {
            UPDRAFT_SKIP(
                "set UPDRAFT_IMAGE_TESTS=<hypervisor>, UPDRAFT_VM_IMAGE, UPDRAFT_VM_CALLBACK and UPDRAFT_VM_CALLS");
        }

        test::TempDir dir;
        const std::string tool = DiskImage::defaultTool();
        const std::string seed = dir.path() + "/user-data";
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
            const vm_hosts::VmSettings vms;

            return std::make_unique<FusionHost>(vms.vmcli, vms.vmrun, exec);
        };

        REQUIRE(hosts.contains(hypervisor));

        const auto host = hosts.at(hypervisor)();

        REQUIRE(base::Fs::writeFileAtomic(seed, Text::replaceAll(kSeed, "CALLBACK", envValue("UPDRAFT_VM_CALLBACK"))));

        VmCreate order = request(dir.path(), hypervisor);
        const std::string tag = LibvirtHost::newUuid().substr(0, 6);
        const std::string prefix = hypervisor == "fusion" ? "00:50:56:12:34:5" : "52:54:00:12:34:5";
        order.entry.name = "updraft-" + tag;
        order.entry.mac = prefix + "1";
        order.entry.spec->arch = VmRunner::nativeArch();
        order.entry.spec->diskGib = 6;

        order.network.places =
        {
            {
                "fusion",
                "nat"
            },
            {
                "utm",
                "shared"
            },
            {
                "libvirt",
                "user"
            },
            {
                "virtualbox",
                "nat"
            },
            {
                "qemu",
                "user"
            }
        };

        order.disk = dir.path() + "/image." + host->diskFormat();
        order.bootDisk = dir.path() + "/seed.img";

        const auto problem =
            DiskImage(tool, exec).write(envValue("UPDRAFT_VM_IMAGE"), "qcow2", order.disk, host->diskFormat(), 6);

        REQUIRE_MESSAGE(problem.code.empty(), problem.detail);
        UPDRAFT_COMPARE(BootDisk::writeSeed(order.bootDisk, order.entry.name, seed), std::string());

        const VmCreated made = host->create(order);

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

        const auto first = called(*host, made.id, tag, order.entry.mac, 1);
        const auto second = called(*host, made.id, tag, order.entry.mac, 2);

        UPDRAFT_COMPARE(first.at("name"), order.entry.name);
        UPDRAFT_COMPARE(second.at("uuid"), first.at("uuid")); // what tells a copy stays while a VM is the same
        REQUIRE(std::stoll(first.at("disk")) > (std::int64_t(4) << 30)); // grown from the image's 3 GiB

        VmCreate copy = order;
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

        const std::string name = "updraft-" + tag;
        const std::string with = "mac=" + Text::replaceAll(mac, ":", "%3A");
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

        VmCreate order = request(dir.path(), "tart"); // a stopped VM is a template
        order.entry.name = "updraft-test-template";
        order.entry.spec->arch = VmRunner::nativeArch();

        order.bootDisk.clear();

        const VmCreated plain = host.create(order);

        REQUIRE_MESSAGE(plain.code.empty(), plain.error);

        VmCreate copy = order;
        copy.entry.name = "updraft-test-copy";
        copy.entry.mac = "52:54:00:12:34:57";

        copy.entry.spec.reset();
        copy.templateRef = order.entry.name;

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
        VmCreate order = request(dir.path(), "libvirt");
        order.entry.name = "updraft-test-" + LibvirtHost::newUuid().substr(0, 8);
        order.entry.spec->arch = VmRunner::nativeArch();
        order.entry.spec->memoryMib = 512;
        order.entry.spec->diskGib = 4;
        order.network.places["libvirt"] = "user";
        order.bootDisk = dir.path() + "/b.img";

        REQUIRE(base::Fs::writeFileAtomic(order.bootDisk, std::string(1 << 20, '\0')));

        const VmCreated made = host.create(order);

        REQUIRE_MESSAGE(made.code.empty(), made.error);
        UPDRAFT_COMPARE(made.mac, order.entry.mac);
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

        VmCreate copy = order; // from the one just made, and from one without a boot disk
        copy.entry.name += "-copy";
        copy.entry.mac = "52:54:00:12:34:57";

        copy.entry.spec.reset();
        copy.templateRef = made.id;

        const VmCreated withoutIt = host.create(copy); // the original's boot disk stays behind

        REQUIRE_MESSAGE(withoutIt.code.empty(), withoutIt.error);
        UPDRAFT_COMPARE(host.remove(withoutIt.id), std::string());
        order.bootDisk.clear();
        UPDRAFT_COMPARE(host.remove(made.id), std::string());
        REQUIRE(!base::Fs::existsAny(VmFolder::path(dir.path(), order.entry.name)));

        const VmCreated plain = host.create(order);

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

UPDRAFT_CASE(TstVmHosts, everyNameHasItsClass)
UPDRAFT_CASE(TstVmHosts, networksOfAMac)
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
