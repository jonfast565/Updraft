// Proxmox VE: what its API is asked, how its answers and tasks are read, and that only the agent's own VM is touched. A
// stand-in plays the server; with UPDRAFT_PROXMOX_TESTS=<file with an agent's config> one case does it all on a real one.
#include "updraft/agent/ProxmoxHost.h"
#include "updraft/agent/VmRunner.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Text.h"
#include "updraft/base/Url.h"

#include "RootText.h"
#include "Test.h"
#include "TestHttpServer.h"
#include "TestLoop.h"

#include <cstdlib>
#include <map>
#include <string>
#include <vector>

using namespace updraft;
using namespace updraft::agent;
using base::Json;
using base::Text;

namespace
{

using Fields = std::map<std::string, std::string>;

VmCreate request()
{
    VmCreate c;
    c.entry.name = "lab01";
    c.entry.hypervisor = "proxmox";
    c.entry.mac = "bc:24:11:12:34:56";
    c.entry.network = "lab";
    c.entry.boot = "disk";
    c.entry.spec = fleet::VmSpec{};
    c.entry.spec->arch = "amd64";
    c.network.proxmox = "vmbr0:20";
    return c;
}

AgentConfig::Vms::Proxmox server()
{
    return { "https://pve.lab:8006", "pve", "local-lvm", "updraft", "", "agent@pve!updraft=0-secret" };
}

// Proxmox: keeps each VM's description and state, and answers a change with a task that takes one look to end.
struct Proxmox
{
    std::vector<std::string> calls;
    std::map<int, Fields> vms;
    std::map<int, Fields> states;
    std::string machine = "q35", exit = "OK", failing, node = "pve";
    int next = 105, polls = 0, lost = 0, pauses = 0;
    bool answerLost = false, leaving = false;
    ProxmoxHost host
    {
        server(),
        [this](const std::string& m, const std::string& p, const ProxmoxApi::Form& f)
        {
            return run(m, p, f);
        },
        [this]
        {
            return leaving;
        },
        [this](int)
        {
            ++pauses;
        }
    };

    static ProxmoxApi::Answer ok(Json data) { return { 200, Json().set("data", std::move(data)).dump(), {} }; }

    static Json object(const Fields& f)
    {
        Json o = Json::Object{};

        for (const auto& [k, v] : f)
        {
            o.set(k, v);
        }

        return o;
    }

    ProxmoxApi::Answer task()
    {
        polls = 0;
        return answerLost ? ProxmoxApi::Answer{ 0, {}, "timed out" }
                          : ok("UPID:" + node + ":0001:0002:qmtask:105:agent@pve!updraft:");
    }

    void add(int vmid, const Fields& f)
    {
        vms[vmid] = f;

        states[vmid] =
        {
            {
                "status",
                "stopped"
            }
        };
    }

    // The cluster's list shows a new VM without its name for some seconds.
    ProxmoxApi::Answer list(bool named) const
    {
        Json all = Json::Array{};

        for (const auto& [vmid, f] : vms)
        {
            all.push(Json()
                         .set("type", "qemu")
                         .set("vmid", vmid)
                         .set("node", node)
                         .set("name", named && f.contains("name") ? f.at("name") : ""));
        }

        return ok(all);
    }

    ProxmoxApi::Answer run(const std::string& method, const std::string& path, const ProxmoxApi::Form& form)
    {
        calls.push_back(method + " " + path +
                        (form.empty() ? "" : " " + base::Url::percentDecode(ProxmoxApi::encode(form))));

        if (!failing.empty() && Text::contains(calls.back(), failing))
        {
            return { 500, R"({"data":null,"message":"it broke on pve, not pve2\n"})", {} };
        }

        if (path == "/cluster/resources")
        {
            return list(false);
        }

        if (method == "GET" && path.ends_with("/qemu"))
        {
            return list(true);
        }

        if (path == "/cluster/nextid")
        {
            return ok(std::to_string(next));
        }

        if (Text::contains(path, "/capabilities/"))
        {
            return ok(Json(Json::Array{ Json().set("type", machine) }));
        }

        if (Text::contains(path, "/tasks/"))
        {
            return poll();
        }

        return change(method, path, Fields(form.begin(), form.end()));
    }

    ProxmoxApi::Answer poll()
    {
        if (lost > 0)
        {
            --lost;
            return { 0, {}, "refused" };
        }

        return ok(++polls < 2 ? Json().set("status", "running")
                              : Json().set("status", "stopped").set("exitstatus", exit));
    }

    ProxmoxApi::Answer change(const std::string& method, const std::string& path, Fields f)
    {
        const auto parts = Text::split(path, '/'); // "", nodes, pve, qemu, <vmid>, ...

        if (parts.size() == 4)
        {
            add(std::stoi(f["vmid"]), f);
            return task();
        }

        const int vmid = std::stoi(parts[4]);

        if (!vms.contains(vmid))
        {
            return { 500, R"({"data":null,"message":"Configuration file does not exist"})", {} };
        }

        if (method == "DELETE")
        {
            vms.erase(vmid);
            return task();
        }

        const std::string verb = parts.back();

        if (method == "GET")
        {
            return ok(object(verb == "config" ? vms[vmid] : states[vmid]));
        }

        if (verb == "clone")
        {
            Fields copy = vms[vmid];
            copy["name"] = f["name"];
            copy["smbios1"] = "uuid=0c0c0c0c-1111-2222-3333-444444444444";

            if (exit == "OK")
            {
                add(std::stoi(f["newid"]), copy);
            }
        }

        if (verb == "config")
        {
            for (const auto& [k, v] : f)
            {
                vms[vmid][k] = v;
            }
        }

        if (verb == "start")
        {
            states[vmid] =
            {
                {
                    "status",
                    "running"
                }
            };
        }

        if (verb == "stop")
        {
            states[vmid] =
            {
                {
                    "status",
                    "stopped"
                }
            };
        }

        if (verb == "suspend")
        {
            states[vmid] =
            {
                {
                    "status",
                    "stopped"
                },
                {
                    "lock",
                    "suspended"
                }
            };
        }

        return task();
    }

    std::string line(const std::string& start) const
    {
        for (const std::string& c : calls)
        {
            if (c.starts_with(start))
            {
                return c;
            }
        }

        return {};
    }

    bool changed() const
    {
        return std::any_of(calls.begin(), calls.end(),
                           [](const std::string& c)
                           {
                               return !c.starts_with("GET ");
                           });
    }
};

} // namespace

class TstProxmox
{
public:
    void makesRunsAndDeletes()
    {
        Proxmox p;
        const VmCreated made = p.host.create(request());
        REQUIRE_MESSAGE(made.code.empty(), made.error);
        UPDRAFT_COMPARE(made.mac, std::string("bc:24:11:12:34:56"));
        const auto id = ProxmoxHost::idFrom(made.id);
        REQUIRE((id && id->vmid == 105));
        const std::string sent = p.line("POST /nodes/pve/qemu ");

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
        REQUIRE((p.host.power(made.id) == VmPower::Stopped));
        UPDRAFT_COMPARE(p.host.start(made.id), std::string());
        REQUIRE((p.host.power(made.id) == VmPower::Running));
        UPDRAFT_COMPARE(p.host.suspend(made.id), std::string());
        REQUIRE(!p.line("POST /nodes/pve/qemu/105/status/suspend todisk=1").empty());
        REQUIRE((p.host.power(made.id) == VmPower::Suspended));
        UPDRAFT_COMPARE(p.host.resume(made.id), std::string());
        p.node = "pve2"; // moved in its cluster
        p.calls.clear();
        UPDRAFT_COMPARE(p.host.remove(made.id), std::string());
        REQUIRE(!p.line("POST /nodes/pve2/qemu/105/status/stop").empty());
        UPDRAFT_COMPARE(p.line("DELETE"),
                        std::string("DELETE /nodes/pve2/qemu/105 purge=1&destroy-unreferenced-disks=0"));
        REQUIRE((p.host.power(made.id) == VmPower::Unknown));
        REQUIRE(!p.host.snapshotsUnsupported().empty());
    }

    // Its number belongs to somebody's VM now.
    void aUsedAgainNumberIsLeftAlone()
    {
        Proxmox p;
        const std::string id = p.host.create(request()).id;
        p.add(105, { { "name", "lab01" }, { "smbios1", "uuid=99999999-1111-2222-3333-444444444444" } });
        p.calls.clear();

        for (const std::string& why :
             { p.host.start(id), p.host.stop(id), p.host.suspend(id), p.host.resume(id), p.host.remove(id) })
        {
            REQUIRE_MESSAGE(Text::contains(why, "belongs to another VM"), why);
        }

        REQUIRE((p.host.power(id) == VmPower::Unknown));
        p.vms[105].erase("smbios1");
        REQUIRE(!p.host.remove(id).empty());
        REQUIRE(!p.host.remove("105").empty());
        REQUIRE(!p.changed());
    }

    void copiesATemplate()
    {
        Proxmox p;
        p.add(9000,
        {
            { "name", "base" },
            { "smbios1", "uuid=0a0a0a0a-1111-2222-3333-444444444444" },
            { "net0", "e1000=BC:24:11:00:00:01,bridge=vmbr9" },
            { "net2", "virtio=BC:24:11:00:00:02,bridge=vmbr1" }
        });
        VmCreate c = request();
        c.entry.spec.reset();
        c.templateRef = "9000";
        const VmCreated made = p.host.create(c);
        REQUIRE_MESSAGE(made.code.empty(), made.error);
        UPDRAFT_COMPARE(made.id, std::string("105/0c0c0c0c-1111-2222-3333-444444444444"));
        UPDRAFT_COMPARE(made.mac, c.entry.mac);
        UPDRAFT_COMPARE(
            p.line("POST /nodes/pve/qemu/9000/clone"),
            std::string("POST /nodes/pve/qemu/9000/clone newid=105&name=lab01&full=1&storage=local-lvm&pool=updraft"));
        UPDRAFT_COMPARE(
            p.line("POST /nodes/pve/qemu/105/config"),
            std::string(
                "POST /nodes/pve/qemu/105/config net0=e1000=bc:24:11:12:34:56,bridge=vmbr0,tag=20&delete=net2"));

        c.entry.name = "lab02";

        p.states[9000] =
        {
            {
                "status",
                "running"
            }
        };

        p.calls.clear();
        REQUIRE(Text::contains(p.host.create(c).error, "must be off"));
        c.templateRef = "base";
        REQUIRE(Text::contains(p.host.create(c).error, "VM number"));
        REQUIRE(!p.changed());

        p.states[9000] =
        {
            {
                "status",
                "stopped"
            }
        };

        c.templateRef = "9000";
        p.next = 106;
        p.exit = "no space left";
        const VmCreated failed = p.host.create(c);
        REQUIRE((failed.id.empty() && Text::contains(failed.error, "no space left")));
    }

    // By number and UUID, and on the node it is on now.
    void copiesItsOwn()
    {
        Proxmox p;
        p.add(9000,
        {
            { "name", "first" },
            { "smbios1", "uuid=0a0a0a0a-1111-2222-3333-444444444444" },
            { "net0", "virtio=BC:24:11:00:00:01,bridge=vmbr0" }
        });
        p.node = "pve2";
        VmCreate c = request();
        c.entry.spec.reset();
        c.sourceId = "9000/0a0a0a0a-1111-2222-3333-444444444444";
        const VmCreated made = p.host.create(c);
        REQUIRE_MESSAGE(made.code.empty(), made.error);
        REQUIRE(!p.line("POST /nodes/pve2/qemu/9000/clone").empty());
        REQUIRE(!p.line("POST /nodes/pve2/qemu/105/config").empty());
        c.entry.name = "lab02";
        c.sourceId = "9000/0b0b0b0b-1111-2222-3333-444444444444";
        p.calls.clear();
        REQUIRE(Text::contains(p.host.create(c).error, "belongs to another VM"));
        REQUIRE(!p.changed());
    }

    // Proxmox takes the image's size, so the disk is made larger afterwards.
    void startsFromAnImage()
    {
        Proxmox p;
        VmCreate c = request();
        c.image = "local:import/debian-13.qcow2";
        const VmCreated made = p.host.create(c);
        REQUIRE_MESSAGE(made.code.empty(), made.error);
        const std::string sent = p.line("POST /nodes/pve/qemu ");
        REQUIRE_MESSAGE(Text::contains(sent, "scsi0=local-lvm:0,import-from=local:import/debian-13.qcow2&"), sent);
        UPDRAFT_COMPARE(p.line("PUT"), std::string("PUT /nodes/pve/qemu/105/resize disk=scsi0&size=20G"));
        Proxmox q;
        q.failing = "/resize";
        const VmCreated half = q.host.create(c);
        REQUIRE((half.code == "tool" && !half.id.empty())); // it can be deleted
    }

    void listsTheNodesVms()
    {
        Proxmox p;
        p.add(9000, { { "name", "Windows-11" } });
        std::string why;
        const auto all = p.host.others(&why);
        REQUIRE_MESSAGE((all && all->size() == 1), why);
        REQUIRE((all->front().name == "Windows-11" && all->front().templateRef == "9000"));
        p.failing = "/qemu";
        REQUIRE((!p.host.others(&why) && !why.empty()));
    }

    void readsDiskSizes()
    {
        const auto size = [](const std::string& disk)
        {
            return ProxmoxHost::diskBytes(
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
            Proxmox p;
            p.add(101, { { "name", "lab01" } });
            UPDRAFT_COMPARE(p.host.create(request()).code, std::string("exists"));
            p.vms.clear();
            p.machine = "virt";
            REQUIRE(Text::contains(p.host.create(request()).error, "runs arm64 VMs"));
            p.machine = "q35";
            p.failing = "POST /nodes/pve/qemu ";
            const VmCreated none = p.host.create(request());
            REQUIRE_MESSAGE(
                (none.id.empty() && Text::contains(none.error, "HTTP 500 (it broke on the node, not pve2)")),
                none.error);
            UPDRAFT_COMPARE(none.error, std::string("Proxmox POST qemu: HTTP 500 (it broke on the node, not pve2)"));
        }

        Proxmox p;
        p.answerLost = true; // made all the same: the agent's, so it can be deleted
        const VmCreated made = p.host.create(request());
        UPDRAFT_COMPARE(made.code, std::string("tool"));
        REQUIRE(!made.id.empty());
        p.answerLost = false;
        p.lost = 5;
        UPDRAFT_COMPARE(p.host.start(made.id), std::string());
        p.lost = 1000;
        REQUIRE(Text::contains(p.host.stop(made.id), "not known how it ended"));
        p.lost = 0;
        p.exit = "WARNINGS: 1";
        UPDRAFT_COMPARE(p.host.start(made.id), std::string());
        p.exit = "start failed on pve: no KVM";
        UPDRAFT_COMPARE(p.host.start(made.id), std::string("start: start failed on the node: no KVM"));
        p.exit = "OK";
        p.leaving = true;
        REQUIRE(Text::contains(p.host.start(made.id), "quitting"));
        p.leaving = false;

        p.states[105] =
        {
            {
                "status",
                "confused"
            }
        };

        REQUIRE(Text::contains(p.host.remove(made.id), "not deleted"));
        REQUIRE(p.vms.contains(105));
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

        UPDRAFT_COMPARE(ProxmoxHost::macFrom("virtio=BC:24:11:00:00:01,bridge=vmbr0"),
                        std::string("bc:24:11:00:00:01"));
        UPDRAFT_COMPARE(ProxmoxHost::macFrom("bridge"), std::string());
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
        test::TestHttpServer http(
            [&](const auto& c, const test::TestHttpServer::Request& r)
            {
                seen.push_back(r);
                const bool moved = r.target.ends_with("/moved");
                const std::string body = R"({"data":"UPID"})";
                c->write((moved ? "HTTP/1.1 302 Found\r\nLocation: /api2/json/other\r\n" : "HTTP/1.1 200 OK\r\n") +
                         std::string("Content-Length: ") + std::to_string(body.size()) +
                         "\r\nConnection: close\r\n\r\n" + body);
                c->close();
            });
        REQUIRE(http.start());
        AgentConfig::Vms::Proxmox s = server();
        s.url = "http://127.0.0.1:" + std::to_string(http.port());
        const ProxmoxApi api(ProxmoxApi::overHttps(s));
        UPDRAFT_COMPARE(
            api.post("/nodes/pve/qemu", { { "boot", "order=scsi0;net0" }, { "name", "a&b" } }).data.asString(),
            std::string("UPID"));
        REQUIRE(api.get("/cluster/resources", { { "type", "vm" } }).ok());
        REQUIRE(api.remove("/nodes/pve/qemu/105", { { "purge", "1" } }).ok());
        REQUIRE(!api.get("/moved").ok());
        REQUIRE(seen.size() == 4);
        UPDRAFT_COMPARE(seen[0].header("authorization"), "PVEAPIToken=" + s.token);
        UPDRAFT_COMPARE(seen[0].body, std::string("boot=order%3Dscsi0%3Bnet0&name=a%26b"));
        UPDRAFT_COMPARE(seen[1].target, std::string("/api2/json/cluster/resources?type=vm"));
        UPDRAFT_COMPARE(seen[2].method + " " + seen[2].target,
                        std::string("DELETE /api2/json/nodes/pve/qemu/105?purge=1"));
        s.url = "http://127.0.0.1:1";
        const auto none = ProxmoxApi(ProxmoxApi::overHttps(s)).get("/version");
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

        const std::vector<std::pair<std::string, std::string>> bad =
        {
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
        VmCreate c = request();
        c.entry.name = "updraft-test-a";
        c.network = config->vms.networks.begin()->second;
        c.entry.spec->memoryMib = 512;
        c.entry.spec->diskGib = 4;
        const VmCreated wrong = host.create(c);
        const bool arm = Text::contains(wrong.error, "runs arm64 VMs");
        c.entry.spec->arch = arm ? "arm64" : "amd64";
        const VmCreated made = arm ? host.create(c) : wrong;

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
        UPDRAFT_COMPARE(host.create(c).code, std::string("exists"));

        VmCreate copy = c;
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

        for (const std::string& name : { c.entry.name, copy.entry.name })
        {
            REQUIRE(std::any_of(all->begin(), all->end(),
                                [&](const VmOther& o)
                                {
                                    return o.name == name;
                                }));
        }

        UPDRAFT_COMPARE(host.remove(own.id), std::string());

        if (const char* name = std::getenv("UPDRAFT_PROXMOX_OTHER"))
        { // a VM of the owner's that the token may see and copy, and nothing else
            const auto theirs = std::find_if(all->begin(), all->end(),
                                             [&](const VmOther& o)
                                             {
                                                 return o.name == name;
                                             });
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
        { // a volume like local:import/debian-13.qcow2, smaller than 4 GiB
            VmCreate from = c;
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
    }
};

UPDRAFT_CASE(TstProxmox, makesRunsAndDeletes)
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
