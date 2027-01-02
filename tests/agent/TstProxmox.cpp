// Proxmox VE: what its API is asked, how its answers and tasks are read, and that only the agent's own VM is touched. A
// stand-in plays the server; with UPDRAFT_PROXMOX_TESTS=<file with an agent's config> one case does it all on a real
// one.
#include "Proxmox.h"
#include "support/RootText.h"
#include "support/Test.h"
#include "support/TestHttpServer.h"
#include "support/TestLoop.h"
#include "updraft/agent_config/AgentConfig.h"
#include "updraft/agent_work/VmRunner.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Text.h"
#include "updraft/machine_facts/OwnedVm.h"
#include "updraft/vm_hosts/ProxmoxConfig.h"
#include "updraft/vm_hosts/ProxmoxHost.h"
#include "updraft/vm_hosts/VmSnapshots.h"

#include <cstdlib>
#include <string>
#include <thread>
#include <vector>

using namespace updraft;
using namespace updraft::agent;
using namespace updraft::vm_hosts;
using base::Json;
using base::Text;

namespace
{

VmCreate request()
{
    VmCreate order;
    order.entry.name = "lab01";
    order.entry.hypervisor = "proxmox";
    order.entry.mac = "bc:24:11:12:34:56";
    order.entry.network = "lab";
    order.entry.boot = "disk";
    order.entry.spec = fleet::VmSpec{};
    order.entry.spec->arch = "amd64";
    order.network.places["proxmox"] = "vmbr0:20";

    return order;
}

}

class TstProxmox
{
public:
    void makesRunsAndDeletes()
    {
        Proxmox proxmox;
        const VmCreated made = proxmox.host.create(request());

        REQUIRE_MESSAGE(made.code.empty(), made.error);
        UPDRAFT_COMPARE(made.mac, std::string("bc:24:11:12:34:56"));

        const auto id = ProxmoxHost::idFrom(made.id);

        REQUIRE((id && id->vmid == 105));

        const std::string sent = proxmox.line("POST /nodes/pve/qemu ");

        for (const std::string part :
             {
                 "vmid=105", "name=lab01", "machine=q35", "bios=ovmf", "cores=2", "memory=2048", "scsi0=local-lvm:20",
                 "pool=updraft", "net0=virtio=bc:24:11:12:34:56,bridge=vmbr0,tag=20", "boot=order=scsi0;net0",
                 "pre-enrolled-keys=0", "cpu=x86-64-v2-AES"
             })
        {
            REQUIRE_MESSAGE(Text::contains(sent, part), sent);
        }

        REQUIRE(Text::contains(sent, "smbios1=uuid=" + id->uuid));
        REQUIRE((proxmox.host.power(made.id) == VmPower::Stopped));
        UPDRAFT_COMPARE(proxmox.host.start(made.id), std::string());
        REQUIRE((proxmox.host.power(made.id) == VmPower::Running));
        UPDRAFT_COMPARE(proxmox.host.suspend(made.id), std::string());
        REQUIRE(!proxmox.line("POST /nodes/pve/qemu/105/status/suspend todisk=1").empty());
        REQUIRE((proxmox.host.power(made.id) == VmPower::Suspended));
        UPDRAFT_COMPARE(proxmox.host.resume(made.id), std::string());
        proxmox.node = "pve2"; // moved in its cluster
        proxmox.calls.clear();
        UPDRAFT_COMPARE(proxmox.host.remove(made.id), std::string());
        REQUIRE(!proxmox.line("POST /nodes/pve2/qemu/105/status/stop").empty());
        UPDRAFT_COMPARE(proxmox.line("DELETE"),
                        std::string("DELETE /nodes/pve2/qemu/105 purge=1&destroy-unreferenced-disks=0"));
        REQUIRE((proxmox.host.power(made.id) == VmPower::Unknown));
    }

    // Through the same checks as on the other hypervisors: the memory goes with the snapshot of a running VM, and what
    // the storage can't do is said.
    void takesSnapshotsAndGoesBack()
    {
        Proxmox proxmox;
        const std::string id = proxmox.host.create(request()).id;
        VmSettings settings;
        settings.maxSnapshots = 2;

        const auto does = [&](fleet::VmEntry::Op op, const std::string& name)
        {
            fleet::VmEntry entry;
            entry.op = op;
            entry.name = "lab01";
            entry.snapshot = name;

            return VmSnapshots(proxmox.host, settings, id, std::nullopt).run(entry);
        };

        using Op = fleet::VmEntry::Op;
        auto step = does(Op::Snapshot, "clean");

        UPDRAFT_COMPARE(step.code + step.detail, std::string());
        REQUIRE(!proxmox.line("POST /nodes/pve/qemu/105/snapshot snapname=clean&vmstate=0").empty());
        REQUIRE((step.list && step.list->total == 1));
        REQUIRE((step.list->taken[0].memory == VmSnapshot::Memory::Without && step.list->taken[0].bytes == -1));

        UPDRAFT_COMPARE(proxmox.host.start(id), std::string());
        step = does(Op::Snapshot, "busy");
        UPDRAFT_COMPARE(step.code + step.detail, std::string());
        REQUIRE(!proxmox.line("POST /nodes/pve/qemu/105/snapshot snapname=busy&vmstate=1").empty());
        REQUIRE(Text::contains(step.said, "with its memory"));
        UPDRAFT_COMPARE(does(Op::Snapshot, "third").code, std::string("snapshot-limit"));
        UPDRAFT_COMPARE(does(Op::DeleteSnapshot, "clean").code, std::string("vm-running"));

        step = does(Op::Revert, "clean");
        UPDRAFT_COMPARE(step.code + step.detail, std::string());
        REQUIRE(step.stopped);
        REQUIRE(!proxmox.line("POST /nodes/pve/qemu/105/snapshot/clean/rollback").empty());

        UPDRAFT_COMPARE(does(Op::DeleteSnapshot, "busy").code, std::string());
        UPDRAFT_COMPARE(proxmox.line("DELETE"), std::string("DELETE /nodes/pve/qemu/105/snapshot/busy"));

        proxmox.canSnapshot = false;
        REQUIRE(Text::contains(does(Op::Snapshot, "other").detail, "makes no snapshots"));
        proxmox.avail = "1000";
        UPDRAFT_COMPARE(does(Op::Snapshot, "other").code, std::string("disk-space"));
    }

    // By its number and its hardware UUID together; what can't be told from others for certain is left alone.
    void adoptsSomebodysVm()
    {
        Proxmox proxmox;

        proxmox.add(200, { { "name", "xp" }, { "smbios1", "uuid=99999999-1111-2222-3333-444444444444" } });
        proxmox.add(201, { { "name", "bare" } });
        proxmox.add(
            202, { { "name", "t" }, { "template", "1" }, { "smbios1", "uuid=99999999-1111-2222-3333-444444444445" } });

        std::string why;
        const auto all = proxmox.host.others(&why);

        REQUIRE((all && all->size() == 3));
        UPDRAFT_COMPARE(proxmox.host.adopt((*all)[0], &why), std::string("200/99999999-1111-2222-3333-444444444444"));
        UPDRAFT_COMPARE(proxmox.host.adopt((*all)[1], &why), std::string());
        REQUIRE(Text::contains(why, "no hardware UUID"));
        UPDRAFT_COMPARE(proxmox.host.adopt((*all)[2], &why), std::string());
        REQUIRE(Text::contains(why, "template"));
        REQUIRE(!proxmox.changed());
    }

    void shutsDownAndResets()
    {
        Proxmox proxmox;
        const std::string id = proxmox.host.create(request()).id;

        UPDRAFT_COMPARE(proxmox.host.start(id), std::string());
        UPDRAFT_COMPARE(proxmox.host.reset(id), std::string());
        REQUIRE(!proxmox.line("POST /nodes/pve/qemu/105/status/reset").empty());
        UPDRAFT_COMPARE(proxmox.host.shutDown(id), std::string());
        REQUIRE(!proxmox.line("POST /nodes/pve/qemu/105/status/shutdown timeout=240&forceStop=0").empty());
        REQUIRE((proxmox.host.power(id) == VmPower::Stopped));
    }

    // Its number belongs to somebody's VM now.
    void aUsedAgainNumberIsLeftAlone()
    {
        Proxmox proxmox;
        const std::string id = proxmox.host.create(request()).id;

        proxmox.add(105, { { "name", "lab01" }, { "smbios1", "uuid=99999999-1111-2222-3333-444444444444" } });
        proxmox.calls.clear();

        for (const std::string& why :
        {
            proxmox.host.start(id), proxmox.host.stop(id), proxmox.host.suspend(id), proxmox.host.resume(id),
            proxmox.host.remove(id), proxmox.host.shutDown(id), proxmox.host.reset(id),
            proxmox.host.takeSnapshot(id, "one"), proxmox.host.revertTo(id, "one"),
            proxmox.host.deleteSnapshot(id, "one")
        })
        {
            REQUIRE_MESSAGE(Text::contains(why, "belongs to another VM"), why);
        }

        REQUIRE((proxmox.host.power(id) == VmPower::Unknown));
        proxmox.vms[105].erase("smbios1");
        REQUIRE(!proxmox.host.remove(id).empty());
        REQUIRE(!proxmox.host.remove("105").empty());
        REQUIRE(!proxmox.changed());
    }

    void copiesATemplate()
    {
        Proxmox proxmox;

        proxmox.add(9000,
        {
            { "name", "base" },
            { "smbios1", "uuid=0a0a0a0a-1111-2222-3333-444444444444" },
            { "net0", "e1000=BC:24:11:00:00:01,bridge=vmbr9" },
            { "net2", "virtio=BC:24:11:00:00:02,bridge=vmbr1" }
        });

        VmCreate order = request();

        order.entry.spec.reset();
        order.templateRef = "9000";

        const VmCreated made = proxmox.host.create(order);

        REQUIRE_MESSAGE(made.code.empty(), made.error);
        UPDRAFT_COMPARE(made.id, std::string("105/0c0c0c0c-1111-2222-3333-444444444444"));
        UPDRAFT_COMPARE(made.mac, order.entry.mac);
        UPDRAFT_COMPARE(
            proxmox.line("POST /nodes/pve/qemu/9000/clone"),
            std::string("POST /nodes/pve/qemu/9000/clone newid=105&name=lab01&full=1&storage=local-lvm&pool=updraft"));
        UPDRAFT_COMPARE(
            proxmox.line("POST /nodes/pve/qemu/105/config"),
            std::string(
                "POST /nodes/pve/qemu/105/config net0=e1000=bc:24:11:12:34:56,bridge=vmbr0,tag=20&delete=net2"));

        order.entry.name = "lab02";

        proxmox.states[9000] =
        {
            {
                "status",
                "running"
            }
        };

        proxmox.calls.clear();
        REQUIRE(Text::contains(proxmox.host.create(order).error, "must be off"));
        order.templateRef = "base";
        REQUIRE(Text::contains(proxmox.host.create(order).error, "VM number"));
        REQUIRE(!proxmox.changed());

        proxmox.states[9000] =
        {
            {
                "status",
                "stopped"
            }
        };

        order.templateRef = "9000";
        proxmox.next = 106;
        proxmox.exit = "no space left";

        const VmCreated failed = proxmox.host.create(order);

        REQUIRE((failed.id.empty() && Text::contains(failed.error, "no space left")));
    }

    // By number and UUID, and on the node it is on now.
    void copiesItsOwn()
    {
        Proxmox proxmox;

        proxmox.add(9000,
        {
            { "name", "first" },
            { "smbios1", "uuid=0a0a0a0a-1111-2222-3333-444444444444" },
            { "net0", "virtio=BC:24:11:00:00:01,bridge=vmbr0" }
        });
        proxmox.node = "pve2";

        VmCreate order = request();

        order.entry.spec.reset();
        order.sourceId = "9000/0a0a0a0a-1111-2222-3333-444444444444";

        const VmCreated made = proxmox.host.create(order);

        REQUIRE_MESSAGE(made.code.empty(), made.error);
        REQUIRE(!proxmox.line("POST /nodes/pve2/qemu/9000/clone").empty());
        REQUIRE(!proxmox.line("POST /nodes/pve2/qemu/105/config").empty());
        order.entry.name = "lab02";
        order.sourceId = "9000/0b0b0b0b-1111-2222-3333-444444444444";
        proxmox.calls.clear();
        REQUIRE(Text::contains(proxmox.host.create(order).error, "belongs to another VM"));
        REQUIRE(!proxmox.changed());
    }

    // Proxmox takes the image's size, so the disk is made larger afterwards.
    void startsFromAnImage()
    {
        Proxmox proxmox;
        VmCreate order = request();
        order.image = "local:import/debian-13.qcow2";
        const VmCreated made = proxmox.host.create(order);

        REQUIRE_MESSAGE(made.code.empty(), made.error);

        const std::string sent = proxmox.line("POST /nodes/pve/qemu ");

        REQUIRE_MESSAGE(Text::contains(sent, "scsi0=local-lvm:0,import-from=local:import/debian-13.qcow2&"), sent);
        UPDRAFT_COMPARE(proxmox.line("PUT"), std::string("PUT /nodes/pve/qemu/105/resize disk=scsi0&size=20G"));

        Proxmox otherProxmox;
        otherProxmox.failing = "/resize";
        const VmCreated half = otherProxmox.host.create(order);

        REQUIRE((half.code == "tool" && !half.id.empty())); // it can be deleted
    }

    void listsTheNodesVms()
    {
        Proxmox proxmox;

        proxmox.add(9000, { { "name", "Windows-11" } });

        std::string why;
        const auto all = proxmox.host.others(&why);

        REQUIRE_MESSAGE((all && all->size() == 1), why);
        REQUIRE((all->front().name == "Windows-11" && all->front().templateRef == "9000"));
        proxmox.failing = "/qemu";
        REQUIRE((!proxmox.host.others(&why) && !why.empty()));
    }

    void readsDiskSizes()
    {
        const auto size = [](const std::string& disk)
        {
            return ProxmoxConfig::diskBytes(
                base::Json().set("scsi0", disk).set("efidisk0", "a:1,size=900G").set("memory", 5));
        };

        UPDRAFT_COMPARE(size("local-lvm:vm-1-disk-0,iothread=1,size=20G"), std::int64_t(20) << 30);
        UPDRAFT_COMPARE(size("local:1/a.qcow2,size=2T"), std::int64_t(2) << 40);
        UPDRAFT_COMPARE(size("a:b,size=528M"), std::int64_t(528) << 20);

        for (const char* bad :
        {
            "", "none", "a:b", "a:b,size=", "a:b,size=G", "a:b,size=xG", "a:b,size=-1G", "a:b,size=5X",
            "a:b,size=999999999T"
        })
        {
            REQUIRE_MESSAGE(size(bad) == -1, bad);
        }
    }

    void failuresAndTasks()
    {
        {
            Proxmox proxmox;

            proxmox.add(101, { { "name", "lab01" } });
            UPDRAFT_COMPARE(proxmox.host.create(request()).code, std::string("exists"));
            proxmox.vms.clear();
            proxmox.machine = "virt";
            REQUIRE(Text::contains(proxmox.host.create(request()).error, "runs arm64 VMs"));
            proxmox.machine = "q35";
            proxmox.failing = "POST /nodes/pve/qemu ";

            const VmCreated none = proxmox.host.create(request());

            REQUIRE_MESSAGE(
                (none.id.empty() && Text::contains(none.error, "HTTP 500 (it broke on the node, not pve2)")),
                none.error);
            UPDRAFT_COMPARE(none.error, std::string("Proxmox POST qemu: HTTP 500 (it broke on the node, not pve2)"));
        }

        Proxmox proxmox;
        proxmox.answerLost = true; // made all the same: the agent's, so it can be deleted
        const VmCreated made = proxmox.host.create(request());

        UPDRAFT_COMPARE(made.code, std::string("tool"));
        REQUIRE(!made.id.empty());
        proxmox.answerLost = false;
        proxmox.lost = 5;
        UPDRAFT_COMPARE(proxmox.host.start(made.id), std::string());
        proxmox.lost = 1000;
        REQUIRE(Text::contains(proxmox.host.stop(made.id), "not known how it ended"));
        proxmox.lost = 0;
        proxmox.exit = "WARNINGS: 1";
        UPDRAFT_COMPARE(proxmox.host.start(made.id), std::string());
        proxmox.exit = "start failed on pve: no KVM";
        UPDRAFT_COMPARE(proxmox.host.start(made.id), std::string("start: start failed on the node: no KVM"));
        proxmox.exit = "OK";
        proxmox.leaving = true;
        REQUIRE(Text::contains(proxmox.host.start(made.id), "quitting"));
        proxmox.leaving = false;

        proxmox.states[105] =
        {
            {
                "status",
                "confused"
            }
        };

        REQUIRE(Text::contains(proxmox.host.remove(made.id), "not deleted"));
        REQUIRE(proxmox.vms.contains(105));
    }

    void answersAreReadStrictly()
    {
        for (const char* good : { "105/0c0c0c0c-1111-2222-3333-444444444444" })
        {
            REQUIRE(ProxmoxHost::idFrom(good));
        }

        for (const char* bad :
             {
                 "", "105", "99/0c0c0c0c-1111-2222-3333-444444444444", "0105/0c0c0c0c-1111-2222-3333-444444444444",
                 "105/x", "105/0C0C0C0C-1111-2222-3333-444444444444"
             })
        {
            REQUIRE_MESSAGE(!ProxmoxHost::idFrom(bad), bad);
        }

        for (const char* good : { "vmbr0", "vmbr0:20", "lab.net" })
        {
            REQUIRE_MESSAGE(ProxmoxHost::validNetwork(good), good);
        }

        for (const char* bad : { "", "vmbr0:", "vmbr0:0", "vmbr0:4095", "vmbr0,tag=1", "a b", ":5", "vmbr0:5:6" })
        {
            REQUIRE_MESSAGE(!ProxmoxHost::validNetwork(bad), bad);
        }

        for (const char* good : { "root@pam!a=1-2", "agent@pve!updraft=0-f" })
        {
            REQUIRE_MESSAGE(ProxmoxApi::validToken(good), good);
        }

        for (const char* bad :
             { "", "agent@pve", "agent!x=1", "agent@pve!x", "agent@pve!x=", "agent@pve!x=1\r\nA: b", "a b@pve!x=1" })
        {
            REQUIRE_MESSAGE(!ProxmoxApi::validToken(bad), bad);
        }

        UPDRAFT_COMPARE(ProxmoxConfig::macFrom("virtio=BC:24:11:00:00:01,bridge=vmbr0"),
                        std::string("bc:24:11:00:00:01"));
        UPDRAFT_COMPARE(ProxmoxConfig::macFrom("bridge"), std::string());

        const auto refused = ProxmoxApi::read(
            "x", { 400, R"({"errors":{"net0":"bad\nvalue"},"message":"Parameter verification failed."})", {} });

        UPDRAFT_COMPARE(refused.error, std::string("x: HTTP 400 (Parameter verification failed.; net0: bad value)"));
        REQUIRE(!ProxmoxApi::read("x", { 200, "<html>", {} }).ok());
        REQUIRE(!ProxmoxApi::read("x", { 200, "{}", {} }).ok());
        REQUIRE(!ProxmoxApi::read("x", { 302, R"({"data":1})", {} }).ok());
        REQUIRE(ProxmoxApi::read("x", { 200, R"({"data":null})", {} }).ok());
    }

    // The real client against a small server: the token's header, the form, and no message with the token in it.
    void speaksHttp()
    {
        std::vector<test::TestHttpServer::Request> seen;

        const auto handler = [&](const auto& c, const test::TestHttpServer::Request& r)
        {
            seen.push_back(r);

            const bool moved = r.target.ends_with("/moved");
            const std::string body = R"({"data":"UPID"})";

            c->write((moved ? "HTTP/1.1 302 Found\r\nLocation: /api2/json/other\r\n" : "HTTP/1.1 200 OK\r\n") +
                     std::string("Content-Length: ") + std::to_string(body.size()) + "\r\nConnection: close\r\n\r\n" +
                     body);
            c->close();
        };

        test::TestHttpServer http(handler);

        REQUIRE(http.start());

        vm_hosts::VmSettings::Proxmox proxmox = Proxmox::server();
        proxmox.url = "http://127.0.0.1:" + std::to_string(http.port());
        const ProxmoxApi api(ProxmoxApi::overHttps(proxmox));

        UPDRAFT_COMPARE(
            api.post("/nodes/pve/qemu", { { "boot", "order=scsi0;net0" }, { "name", "a&b" } }).data.asString(),
            std::string("UPID"));
        REQUIRE(api.get("/cluster/resources", { { "type", "vm" } }).ok());
        REQUIRE(api.remove("/nodes/pve/qemu/105", { { "purge", "1" } }).ok());
        REQUIRE(!api.get("/moved").ok());
        REQUIRE(seen.size() == 4);
        UPDRAFT_COMPARE(seen[0].header("authorization"), "PVEAPIToken=" + proxmox.token);
        UPDRAFT_COMPARE(seen[0].body, std::string("boot=order%3Dscsi0%3Bnet0&name=a%26b"));
        UPDRAFT_COMPARE(seen[1].target, std::string("/api2/json/cluster/resources?type=vm"));
        UPDRAFT_COMPARE(seen[2].method + " " + seen[2].target,
                        std::string("DELETE /api2/json/nodes/pve/qemu/105?purge=1"));
        proxmox.url = "http://127.0.0.1:1";

        const auto none = ProxmoxApi(ProxmoxApi::overHttps(proxmox)).get("/version");

        REQUIRE((!none.ok() && !Text::contains(none.error, "secret") && !Text::contains(none.error, "127.0.0.1")));
    }

    void theOwnersSettings()
    {
        const auto config = [](const std::string& vms, std::string* err)
        {
            return AgentConfig::fromJson(
                R"({"policy_repo":"a/b","root_certificate":")" UPDRAFT_TEST_ROOT
                R"(","machine_id":"m","platform":"macos-arm64","state_dir":"/s","ipc_name":"i","vms":)" +
                    vms + "}",
                err);
        };

        const auto with = [](const std::string& change)
        {
            return R"({"hypervisors":["proxmox"],"proxmox":{"url":"https://pve.lab:8006/","node":"pve","storage":"local-lvm","token":"a@pve!t=1")" +
                   change + "}}";
        };

        std::string err;
        const auto good = config(with(R"(,"pool":"updraft","ca_file":"/etc/ca.pem")"), &err);

        REQUIRE_MESSAGE(good, err);
        UPDRAFT_COMPARE(good->vms.proxmox.url, std::string("https://pve.lab:8006"));

        REQUIRE(good->vms.proxmox.page.empty()); // told to nobody unless the owner says it
        UPDRAFT_COMPARE(config(with(R"(,"page":"https://10.0.0.2:8006/")"), &err)->vms.proxmox.page,
                        std::string("https://10.0.0.2:8006"));

        const std::vector<std::pair<std::string, std::string>> bad =
        {
            {
                with(R"(,"page":"http://127.0.0.1:8006")"),
                "proxmox.page"
            },
            {
                with(R"(,"page":"https://pve.lab/x")"),
                "proxmox.page"
            },
            {
                R"({"hypervisors":["proxmox"]})",
                "which server"
            },
            {
                R"({"proxmox":{"url":"http://pve.lab:8006","node":"pve","storage":"s","token":"a@pve!t=1"}})",
                "proxmox.url"
            },
            {
                R"({"proxmox":{"url":"https://u:p@pve.lab","node":"pve","storage":"s","token":"a@pve!t=1"}})",
                "proxmox.url"
            },
            {
                R"({"proxmox":{"url":"https://pve.lab/x","node":"pve","storage":"s","token":"a@pve!t=1"}})",
                "proxmox.url"
            },
            {
                R"({"proxmox":{"url":"https://pve.lab","node":"p/v","storage":"s","token":"a@pve!t=1"}})",
                "a node and a storage"
            },
            {
                R"({"proxmox":{"url":"https://pve.lab","node":"pve","storage":"s","token":"nope"}})",
                "proxmox.token"
            },
            {
                with(R"(,"ca_file":"ca.pem")"),
                "ca_file"
            },
            {
                with(R"(,"pool":"a b")"),
                "pool"
            },
            {
                R"({"networks":{"lab":{"proxmox":"vmbr0,firewall=0"}}})",
                ".proxmox must be a bridge"
            },
        };

        for (const auto& [vms, expect] : bad)
        {
            REQUIRE_MESSAGE(!config(vms, &err), vms);
            REQUIRE_MESSAGE(Text::contains(err, expect), err);
        }

        fleet::Vms read;

        const auto refusal = [&](const std::string& rest)
        {
            err.clear();
            (void)fleet::Vms::read(
                *Json::parse(
                    R"([{"op":"create","name":"a","hypervisor":"proxmox","mac":"bc:24:11:00:00:01","network":"lab",)" +
                    rest + "}]"),
                &read, &err);
            return err;
        };

        UPDRAFT_COMPARE(refusal(R"("spec":{"arch":"amd64"},"boot":"disk")"), std::string());
        REQUIRE(Text::contains(refusal(R"("spec":{"arch":"amd64"})"), "boot must be disk on proxmox"));
        REQUIRE(Text::contains(
            refusal(R"("boot":"disk","spec":{"arch":"arm64","guest":"windows","memory_mib":4096,"disk_gib":64})"),
            "needs arch amd64"));
    }

    void aRealServer()
    {
        const char* file = std::getenv("UPDRAFT_PROXMOX_TESTS");

        if (!file)
        {
            MESSAGE(
                "skipped: set UPDRAFT_PROXMOX_TESTS to a file with an agent's config whose vms names a Proxmox server");
            return;
        }

        std::string err;
        const auto config = AgentConfig::fromJson(base::Fs::readFile(file, 1 << 20).value_or(""), &err);

        REQUIRE_MESSAGE(config, err);
        REQUIRE(!config->vms.networks.empty());

        ProxmoxHost host(config->vms.proxmox, ProxmoxApi::overHttps(config->vms.proxmox));
        VmCreate order = request();
        order.entry.name = "updraft-test-a";
        order.network = config->vms.networks.begin()->second;
        order.entry.spec->memoryMib = 512;
        order.entry.spec->diskGib = 4;
        const VmCreated wrong = host.create(order);
        const bool arm = Text::contains(wrong.error, "runs arm64 VMs");
        order.entry.spec->arch = arm ? "arm64" : "amd64";
        const VmCreated made = arm ? host.create(order) : wrong;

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
        UPDRAFT_COMPARE(made.mac, order.entry.mac);
        UPDRAFT_COMPARE(host.create(order).code, std::string("exists"));

        VmCreate copy = order;
        copy.entry.name = "updraft-test-b";
        copy.entry.mac = "bc:24:11:12:34:57";

        copy.entry.spec.reset();
        copy.templateRef = std::to_string(ProxmoxHost::idFrom(made.id)->vmid);

        const VmCreated copied = host.create(copy);

        Gone goneToo
        {
            host,
            copied.id
        };

        REQUIRE_MESSAGE(copied.code.empty(), copied.error);
        UPDRAFT_COMPARE(copied.mac, copy.entry.mac);
        REQUIRE(ProxmoxHost::idFrom(copied.id)->uuid != ProxmoxHost::idFrom(made.id)->uuid);
        UPDRAFT_COMPARE(host.remove(copied.id), std::string());

        copy.templateRef.clear(); // the agent's own, by its recorded id
        copy.sourceId = made.id;

        const VmSource size = host.source(made.id);

        UPDRAFT_COMPARE(size.diskBytes, std::int64_t(4) << 30);

        const VmCreated own = host.create(copy);

        Gone goneOwn
        {
            host,
            own.id
        };

        REQUIRE_MESSAGE(own.code.empty(), own.error);

        std::string why;
        const auto all = host.others(&why);

        REQUIRE_MESSAGE(all, why);

        for (const std::string& name : { order.entry.name, copy.entry.name })
        {
            const auto hasName = [&](const VmOther& o)
            {
                return o.name == name;
            };

            REQUIRE(std::ranges::any_of(*all, hasName));
        }

        UPDRAFT_COMPARE(host.remove(own.id), std::string());

        if (const char* name = std::getenv("UPDRAFT_PROXMOX_OTHER"))
        {
            // a VM of the owner's that the token may see and copy, and nothing else
            const auto hasName = [&](const VmOther& o)
            {
                return o.name == name;
            };

            const auto theirs = std::ranges::find_if(*all, hasName);

            REQUIRE((theirs != all->end() && theirs->power == VmPower::Stopped));

            VmCreate from = copy;
            from.entry.name = "updraft-test-d";
            from.entry.fromVm = name;

            from.sourceId.clear();
            from.templateRef = theirs->templateRef;

            const VmCreated taken = host.create(from);

            Gone goneTaken
            {
                host,
                taken.id
            };

            REQUIRE_MESSAGE(taken.code.empty(), taken.error);
            UPDRAFT_COMPARE(host.remove(taken.id), std::string());
        }

        if (const char* image = std::getenv("UPDRAFT_PROXMOX_IMAGE"))
        {
            // a volume like local:import/debian-13.qcow2, smaller than 4 GiB
            VmCreate from = order;
            from.entry.name = "updraft-test-c";
            from.entry.mac = "bc:24:11:12:34:58";
            from.image = image;
            const VmCreated filled = host.create(from);

            Gone goneFilled
            {
                host,
                filled.id
            };

            REQUIRE_MESSAGE(filled.code.empty(), filled.error);
            UPDRAFT_COMPARE(host.source(filled.id).diskBytes, std::int64_t(4) << 30);
            UPDRAFT_COMPARE(host.start(filled.id), std::string());
            UPDRAFT_COMPARE(host.remove(filled.id), std::string());
        }

        REQUIRE((host.power(made.id) == VmPower::Stopped));
        UPDRAFT_COMPARE(host.start(made.id), std::string());
        REQUIRE((host.power(made.id) == VmPower::Running));
        UPDRAFT_COMPARE(host.suspend(made.id), std::string());
        REQUIRE((host.power(made.id) == VmPower::Suspended));
        UPDRAFT_COMPARE(host.resume(made.id), std::string());
        REQUIRE((host.power(made.id) == VmPower::Running));
        UPDRAFT_COMPARE(host.stop(made.id), std::string());
        REQUIRE((host.power(made.id) == VmPower::Stopped));
        UPDRAFT_COMPARE(host.start(made.id), std::string());
        UPDRAFT_COMPARE(host.suspend(made.id), std::string());
        UPDRAFT_COMPARE(host.remove(made.id), std::string()); // with its memory saved
        REQUIRE((host.power(made.id) == VmPower::Unknown));

        if (const char* name = std::getenv("UPDRAFT_PROXMOX_ADOPT"))
        {
            theOwnersVm(host, name);
        }
    }

    // A VM `proxmox-setup --adopt` gave the rights to, whose system switches itself off when asked to.
    static void theOwnersVm(ProxmoxHost& host, const std::string& name)
    {
        std::string why;
        const auto all = host.others(&why);

        REQUIRE_MESSAGE(all, why);

        const auto it = std::ranges::find(*all, name, &VmOther::name);

        REQUIRE(it != all->end());

        const std::string id = host.adopt(*it, &why);

        REQUIRE_MESSAGE(!id.empty(), why);

        UPDRAFT_COMPARE(host.start(id), std::string());
        UPDRAFT_COMPARE(host.takeSnapshot(id, "with-memory"), std::string());
        UPDRAFT_COMPARE(host.reset(id), std::string());
        REQUIRE((host.power(id) == VmPower::Running));
        std::this_thread::sleep_for(std::chrono::seconds(25)); // its system starts
        UPDRAFT_COMPARE(host.shutDown(id), std::string());

        for (int i = 0; i < 60 && host.power(id) != VmPower::Stopped; ++i)
        {
            std::this_thread::sleep_for(std::chrono::seconds(1));
        }

        REQUIRE((host.power(id) == VmPower::Stopped));
        UPDRAFT_COMPARE(host.takeSnapshot(id, "off"), std::string());

        auto names = host.snapshots(id, &why);

        REQUIRE_MESSAGE(names, why);
        UPDRAFT_COMPARE(names->size(), std::size_t(2));
        UPDRAFT_COMPARE(host.revertTo(id, "with-memory"), std::string());
        UPDRAFT_COMPARE(host.stop(id), std::string());
        UPDRAFT_COMPARE(host.deleteSnapshot(id, "off"), std::string());
        UPDRAFT_COMPARE(host.deleteSnapshot(id, "with-memory"), std::string());
        names = host.snapshots(id, &why);
        REQUIRE((names && names->empty()));

        const std::string refused = host.remove(id); // the token has no right to

        MESSAGE("deleting it: " << refused);
        REQUIRE((!refused.empty() && host.power(id) == VmPower::Stopped));
    }
};

UPDRAFT_CASE(TstProxmox, makesRunsAndDeletes)
UPDRAFT_CASE(TstProxmox, takesSnapshotsAndGoesBack)
UPDRAFT_CASE(TstProxmox, adoptsSomebodysVm)
UPDRAFT_CASE(TstProxmox, shutsDownAndResets)
UPDRAFT_CASE(TstProxmox, aUsedAgainNumberIsLeftAlone)
UPDRAFT_CASE(TstProxmox, copiesATemplate)
UPDRAFT_CASE(TstProxmox, copiesItsOwn)
UPDRAFT_CASE(TstProxmox, startsFromAnImage)
UPDRAFT_CASE(TstProxmox, listsTheNodesVms)
UPDRAFT_CASE(TstProxmox, readsDiskSizes)
UPDRAFT_CASE(TstProxmox, failuresAndTasks)
UPDRAFT_CASE(TstProxmox, answersAreReadStrictly)
UPDRAFT_CASE(TstProxmox, speaksHttp)
UPDRAFT_CASE(TstProxmox, theOwnersSettings)
UPDRAFT_CASE(TstProxmox, aRealServer)
