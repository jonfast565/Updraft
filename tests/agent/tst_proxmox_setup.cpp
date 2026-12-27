// updraftd proxmox-setup: what it asks and tells Proxmox's own tools (a stand-in here), the bridge it writes, the config
// that comes out, and that nothing is changed when any check fails.
#include "updraft/agent/AgentConfig.h"
#include "updraft/agent/ProxmoxSetup.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Json.h"
#include "updraft/base/Text.h"

#include "Files.h"
#include "RootText.h"
#include "Test.h"

#include <filesystem>
#include <set>
#include <string>
#include <vector>

using namespace updraft;
using namespace updraft::agent;
using base::Fs;
using base::Json;
using base::Text;

namespace
{

const std::string kConfig =
    R"({"scope":"system","source":{"kind":"https","url":"https://u.example.com"},"root_certificate":")" UPDRAFT_TEST_ROOT
    R"(","machine_id":"m",)"
    R"("platform":"linux-amd64","products":[{"name":"p","repo":"o/r"}],"mine":7})";

// A Proxmox VE server: its files in a folder, and what its tools say and do.
struct Server
{
    test::TempDir dir;
    std::set<std::string> pools, users{ "root@pam" }, roles, tokens;
    std::vector<std::string> changes, log;
    std::string storages = "Name Type Status\nlocal-lvm lvmthin active\n";
    std::string routes = "default via 192.168.1.1 dev vmbr0 \n192.168.1.0/24 dev vmbr0 scope link \n";
    std::string address = "4: vmbr1    inet 10.20.0.1/24 scope global vmbr1\n";
    std::string failing; // the change that fails
    int tokensMade = 0;
    ProxmoxSetup::Options o;

    Server()
    {
        o.pveDir = dir.filePath("pve");
        o.interfaces = dir.filePath("interfaces");
        o.sysNet = dir.filePath("net");
        o.loaders = dir.filePath("ipxe");
        o.dnsmasq = dir.filePath("dnsmasq");
        o.resolvConf = dir.filePath("resolv.conf");
        o.bridge = "vmbr1";

        for (const char* d : { "pve/nodes/pve1", "net/vmbr0/bridge", "net/vmbr0/brif/nic0", "ipxe" })
        {
            REQUIRE(Fs::makeDirs(dir.filePath(d)));
        }

        std::filesystem::create_directory_symlink("nodes/pve1", o.pveDir + "/local");
        put("interfaces", "auto lo\niface lo inet loopback\n");
        put("resolv.conf", "search lab\nnameserver 127.0.0.53\nnameserver 192.168.1.1\n");
    }

    std::string config() const { return Json::parse(kConfig)->set("state_dir", dir.filePath("state")).dump(); }

    void put(const std::string& name, const std::string& text)
    {
        REQUIRE(Fs::writeFileAtomic(dir.filePath(name), text));
    }

    std::string interfaces() const { return *Fs::readFile(o.interfaces, 1 << 20); }

    void isolated()
    {
        o.address = "10.20.0.1/24";
        o.natOut = "vmbr0";
        o.netboot = true;
        put("dnsmasq", "");
        put("ipxe/undionly.kpxe", "bios");
        put("ipxe/ipxe.efi", "efi");
        put("ipxe/ipxe-arm64.efi", "arm");
    }

    static base::Process::Outcome said(std::string text, int code = 0)
    {
        base::Process::Outcome r;
        r.started = true;
        r.exitCode = code;
        (code ? r.errorOutput : r.output) = std::move(text);
        return r;
    }

    static std::string json(const std::set<std::string>& all, const char* key)
    {
        Json list = Json::Array{};

        for (const std::string& e : all)
        {
            list.push(Json().set(key, e));
        }

        return list.dump();
    }

    base::Process::Outcome run(const std::string& program, const std::vector<std::string>& a)
    {
        const std::string line = program + " " + Text::join(a, " ");

        if (program == "pvesm")
        {
            return said(storages);
        }

        if (program == "ip")
        {
            return said(a[2] == "addr" ? address : routes);
        }

        if (line.starts_with("pveum pool list"))
        {
            return said(json(pools, "poolid"));
        }

        if (line.starts_with("pveum user list"))
        {
            return said(json(users, "userid"));
        }

        if (line.starts_with("pveum role list"))
        {
            return said(json(roles, "roleid"));
        }

        if (line.starts_with("pveum user token list"))
        {
            return users.contains(a[3]) ? said(json(tokens, "tokenid")) : said("no such user", 2);
        }

        changes.push_back(line);

        if (!failing.empty() && line.starts_with(failing))
        {
            return said("it broke", 1);
        }

        if (program == "ifup")
        {
            REQUIRE(Fs::makeDirs(o.sysNet + "/" + a[0] + "/bridge"));
        }

        if (line.starts_with("pveum pool add"))
        {
            pools.insert(a[2]);
        }

        if (line.starts_with("pveum user add"))
        {
            users.insert(a[2]);
        }

        if (line.starts_with("pveum role add"))
        {
            roles.insert(a[2]);
        }

        if (line.starts_with("pveum user token remove"))
        {
            tokens.erase(a[4]);
        }

        if (!line.starts_with("pveum user token add"))
        {
            return said("");
        }

        tokens.insert(a[4]);
        return said(R"({"full-tokenid":"agent@pve!updraft","info":{"privsep":"0"},"value":"0000aaaa-000)" +
                    std::to_string(++tokensMade) + R"("})");
    }

    std::optional<std::string> setUp(const std::string& config, std::string* why)
    {
        ProxmoxSetup s(
            o,
            [this](const std::string& p, const std::vector<std::string>& a)
            {
                return run(p, a);
            },
            [this](const std::string& l)
            {
                log.push_back(l);
            });
        return s.run(config, why);
    }

    bool did(const std::string& line) const { return std::find(changes.begin(), changes.end(), line) != changes.end(); }
};

} // namespace

class TstProxmoxSetup
{
public:
    // A bridge that is there: a pool, a user with rights on that pool, storage and bridge only, and the config.
    void usesABridge()
    {
        Server s;
        s.o.bridge = "vmbr0";
        std::string why;
        const auto made = s.setUp(s.config(), &why);
        REQUIRE_MESSAGE(made, why);

        for (const char* line :
             {
                 "pveum pool add updraft", "pveum acl modify /pool/updraft --users agent@pve --roles UpdraftVms",
                 "pveum acl modify /storage/local-lvm --users agent@pve --roles UpdraftStore",
                 "pveum acl modify /sdn/zones/localnetwork/vmbr0 --users agent@pve --roles UpdraftNet"
             })
        {
            REQUIRE_MESSAGE(s.did(line), line);
        }

        UPDRAFT_COMPARE(s.interfaces(), std::string("auto lo\niface lo inet loopback\n"));
        const auto c = AgentConfig::fromJson(*made, &why);
        REQUIRE_MESSAGE(c, why);
        UPDRAFT_COMPARE(c->vms.proxmox.token, std::string("agent@pve!updraft=0000aaaa-0001"));
        UPDRAFT_COMPARE(c->vms.proxmox.node, std::string("pve1"));
        UPDRAFT_COMPARE(c->vms.proxmox.url, std::string("https://localhost:8006"));
        UPDRAFT_COMPARE(c->vms.networks.at("lab").proxmox, std::string("vmbr0"));
        REQUIRE((c->vms.enabled && !c->netboot.enabled));
        UPDRAFT_COMPARE((*Json::parse(*made))["mine"].dump(), std::string("7")); // the rest of the config stays

        for (const std::string& l : s.log)
        {
            REQUIRE(!Text::contains(l, "0000aaaa"));
        }
    }

    // Run again it keeps the token, adds nothing twice and gives the same config.
    void runsAgain()
    {
        Server s;
        s.isolated();
        std::string why;
        const auto first = s.setUp(s.config(), &why);
        REQUIRE_MESSAGE(first, why);
        const std::string net = s.interfaces();
        s.changes.clear();
        const auto second = s.setUp(*first, &why);
        REQUIRE_MESSAGE(second, why);
        UPDRAFT_COMPARE(*second, *first);
        UPDRAFT_COMPARE(s.interfaces(), net);
        UPDRAFT_COMPARE(s.tokensMade, 1);

        for (const std::string& l : s.changes)
        {
            REQUIRE_MESSAGE((l.starts_with("pveum role modify") || l.starts_with("pveum acl modify")), l);
        }

        // with a config that does not hold the token: only when told to replace it
        REQUIRE(!s.setUp(s.config(), &why));
        REQUIRE_MESSAGE(Text::contains(why, "--new-token"), why);
        s.o.newToken = true;
        const auto third = s.setUp(s.config(), &why);
        REQUIRE_MESSAGE(third, why);
        REQUIRE(Text::contains(*third, "0000aaaa-0002"));
        REQUIRE(s.did("pveum user token remove agent@pve updraft"));
    }

    // An isolated bridge with NAT and the boot server on it.
    void makesAnIsolatedBridge()
    {
        Server s;
        s.isolated();
        std::string why;
        const auto made = s.setUp(s.config(), &why);
        REQUIRE_MESSAGE(made, why);
        UPDRAFT_COMPARE(s.changes.front(), std::string("ifup vmbr1"));
        UPDRAFT_COMPARE(
            s.interfaces(),
            "auto lo\niface lo inet loopback\n"
            "\nauto vmbr1\niface vmbr1 inet static\n\taddress 10.20.0.1/24\n\tbridge-ports none\n\tbridge-stp off\n\tbridge-fd 0\n"
            "\tpost-up   echo 1 > /proc/sys/net/ipv4/ip_forward\n"
            "\tpost-up   iptables -t nat -A POSTROUTING -s '10.20.0.0/24' -o vmbr0 -j MASQUERADE\n"
            "\tpost-down iptables -t nat -D POSTROUTING -s '10.20.0.0/24' -o vmbr0 -j MASQUERADE\n");
        UPDRAFT_COMPARE(*Fs::readFile(s.o.interfaces + ".before-updraft", 1000),
                        std::string("auto lo\niface lo inet loopback\n"));
        const Json n = (*Json::parse(*made))["netboot"];
        UPDRAFT_COMPARE(n["dhcp_range"].dump(), std::string(R"(["10.20.0.128","10.20.0.254"])"));
        UPDRAFT_COMPARE(n["dns"].dump(), std::string(R"(["192.168.1.1"])"));
        UPDRAFT_COMPARE(n["ipxe"]["efi"]["name"].asString(), std::string("ipxe-amd64.efi"));
        UPDRAFT_COMPARE(n["ipxe"].object().size(), std::size_t(3));
        UPDRAFT_COMPARE(*Fs::readFile(s.dir.filePath("state/downloads/ipxe-arm64.efi"), 100), std::string("arm"));
    }

    // Every refusal comes before the first change.
    void refusalsChangeNothing()
    {
        const std::vector<std::pair<std::string, std::function<void(Server&)>>> cases =
        {
            {
                "--bridge must name",
                [](Server& s)
                {
                    s.o.bridge = "vmbr1;reboot";
                }
            },
            {
                "--address makes one",
                [](Server& s)
                {
                    s.o.address.clear();
                    s.o.natOut.clear();
                    s.o.netboot = false;
                }
            },
            {
                "private address",
                [](Server& s)
                {
                    s.o.address = "8.8.8.8/24";
                }
            },
            {
                "private address",
                [](Server& s)
                {
                    s.o.address = "10.20.0.0/24";
                }
            },
            {
                "--nat names",
                [](Server& s)
                {
                    s.o.natOut = "vmbr1";
                }
            },
            {
                "no bridge vmbr7",
                [](Server& s)
                {
                    s.o.natOut = "vmbr7";
                }
            },
            {
                "not a Proxmox VE server",
                [](Server& s)
                {
                    s.o.pveDir += "x";
                }
            },
            {
                "certificate of its own",
                [](Server& s)
                {
                    s.put("pve/nodes/pve1/pveproxy-ssl.pem", "x");
                }
            },
            {
                "does not take VM disks",
                [](Server& s)
                {
                    s.storages = "Name Type Status\n";
                }
            },
            {
                "wait to be applied",
                [](Server& s)
                {
                    s.put("interfaces.new", "x");
                }
            },
            {
                "not up",
                [](Server& s)
                {
                    s.put("interfaces", "iface vmbr1 inet manual\n");
                }
            },
            {
                "in use here already (10.20.0.0/16)",
                [](Server& s)
                {
                    s.routes += "10.20.0.0/16 dev vmbr0 \n";
                }
            },
            {
                "in use here already (10.20.0.77)",
                [](Server& s)
                {
                    s.routes += "10.20.0.77 dev wg0 \n";
                }
            },
            {
                "has the port nic1",
                [](Server& s)
                {
                    REQUIRE(Fs::makeDirs(s.dir.filePath("net/vmbr1/bridge")));
                    REQUIRE(Fs::makeDirs(s.dir.filePath("net/vmbr1/brif/nic1")));
                    s.o.natOut.clear();
                }
            },
            {
                "without NAT",
                [](Server& s)
                {
                    REQUIRE(Fs::makeDirs(s.dir.filePath("net/vmbr1/bridge")));
                }
            },
            {
                "does not have the address",
                [](Server& s)
                {
                    REQUIRE(Fs::makeDirs(s.dir.filePath("net/vmbr1/bridge")));
                    s.o.natOut.clear();
                    s.address = "4: vmbr1    inet 10.20.0.11/24 scope\n";
                }
            },
            {
                "apt install",
                [](Server& s)
                {
                    REQUIRE(Fs::remove(s.o.dnsmasq));
                }
            },
            {
                "apt install",
                [](Server& s)
                {
                    s.o.loaders += "x";
                }
            },
            {
                "not in this config",
                [](Server& s)
                {
                    s.users.insert("agent@pve");
                    s.tokens.insert("updraft");
                }
            },
            {
                "max_vms",
                [](Server&) {}
            }, // what the agent itself would refuse
        };

        for (const auto& [expect, spoil] : cases)
        {
            Server s;
            s.isolated();
            spoil(s);
            const std::string before = s.interfaces();
            std::string why;
            Json config = *Json::parse(s.config());

            if (expect == "max_vms")
            {
                config.set("vms", Json().set("max_vms", 0));
            }

            REQUIRE_MESSAGE(!s.setUp(config.dump(), &why), expect);
            REQUIRE_MESSAGE(Text::contains(why, expect), (expect + " | " + why));
            REQUIRE_MESSAGE(s.changes.empty(), expect);
            UPDRAFT_COMPARE(s.interfaces(), before);
        }

        Server s;
        std::string why;
        REQUIRE(!s.setUp("[]", &why));
        REQUIRE(!s.setUp("{", &why));
    }

    void dryRunAndFailure()
    {
        Server s;
        s.isolated();
        s.o.dryRun = true;
        std::string why;
        REQUIRE_MESSAGE(s.setUp(s.config(), &why), why);
        REQUIRE(s.changes.empty());
        UPDRAFT_COMPARE(s.interfaces(), std::string("auto lo\niface lo inet loopback\n"));
        REQUIRE(std::find(s.log.begin(), s.log.end(), "ifup vmbr1") != s.log.end());

        s.o.dryRun = false; // the bridge does not come up: the file is as it was, and nothing else was done
        s.failing = "ifup";
        REQUIRE(!s.setUp(s.config(), &why));
        UPDRAFT_COMPARE(why, std::string("ifup vmbr1: it broke"));
        UPDRAFT_COMPARE(s.interfaces(), std::string("auto lo\niface lo inet loopback\n"));
        UPDRAFT_COMPARE(s.changes.size(), std::size_t(1));
    }

    void subnets()
    {
        const auto n = ProxmoxSetup::subnetFrom("192.168.7.200/24");
        REQUIRE(n);
        UPDRAFT_COMPARE(n->first + " " + n->last, std::string("192.168.7.1 192.168.7.127"));

        for (const char* bad :
        {
            "", "10.0.0.1", "10.0.0.1/8", "10.0.0.1/29", "10.0.0.255/24", "172.32.0.1/24", "10.0.0.1/24x", "10.0.0/24"
        })
        {
            REQUIRE_MESSAGE(!ProxmoxSetup::subnetFrom(bad), bad);
        }
    }
};

UPDRAFT_CASE(TstProxmoxSetup, usesABridge)
UPDRAFT_CASE(TstProxmoxSetup, runsAgain)
UPDRAFT_CASE(TstProxmoxSetup, makesAnIsolatedBridge)
UPDRAFT_CASE(TstProxmoxSetup, refusalsChangeNothing)
UPDRAFT_CASE(TstProxmoxSetup, dryRunAndFailure)
UPDRAFT_CASE(TstProxmoxSetup, subnets)
