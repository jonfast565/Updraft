// updraftd proxmox-setup: what it asks and tells Proxmox's own tools (a stand-in here), the bridge it writes, the
// config that comes out, and that nothing is changed when any check fails.
#include "ProxmoxSetupServer.h"
#include "support/Test.h"
#include "updraft/agent_config/AgentConfig.h"
#include "updraft/agent_work/ProxmoxBuildNet.h"
#include "updraft/agent_work/ProxmoxSetup.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Json.h"
#include "updraft/base/Text.h"

#include <string>
#include <vector>

using namespace updraft;
using namespace updraft::agent;
using base::Fs;
using base::Json;
using base::Text;

class TstProxmoxSetup
{
public:
    // A bridge that is there: a pool, a user with rights on that pool, storage and bridge only, and the config.
    void usesABridge()
    {
        ProxmoxSetupServer server;
        server.o.bridge = "vmbr0";
        std::string why;
        const auto made = server.setUp(server.config(), &why);

        REQUIRE_MESSAGE(made, why);

        for (const char* line :
             {
                 "pveum pool add updraft", "pveum acl modify /pool/updraft --users agent@pve --roles UpdraftVms",
                 "pveum acl modify /storage/local-lvm --users agent@pve --roles UpdraftStore",
                 "pveum acl modify /sdn/zones/localnetwork/vmbr0 --users agent@pve --roles UpdraftNet"
             })
        {
            REQUIRE_MESSAGE(server.did(line), line);
        }

        UPDRAFT_COMPARE(server.interfaces(), std::string("auto lo\niface lo inet loopback\n"));

        const auto config = AgentConfig::fromJson(*made, &why);

        REQUIRE_MESSAGE(config, why);
        UPDRAFT_COMPARE(config->vms.proxmox.token, std::string("agent@pve!updraft=0000aaaa-0001"));
        UPDRAFT_COMPARE(config->vms.proxmox.node, std::string("pve1"));
        UPDRAFT_COMPARE(config->vms.proxmox.url, std::string("https://localhost:8006"));
        UPDRAFT_COMPARE(config->vms.networks.at("lab").on("proxmox"), std::string("vmbr0"));
        REQUIRE((config->vms.enabled && !config->netboot.enabled));
        UPDRAFT_COMPARE((*Json::parse(*made))["mine"].dump(), std::string("7")); // the rest of the config stays

        for (const std::string& l : server.log)
        {
            REQUIRE(!Text::contains(l, "0000aaaa"));
        }
    }

    // Somebody else's VM: rights to run it and none to delete it, and it starts with the server.
    void adoptsOthersVms()
    {
        ProxmoxSetupServer server;
        server.o.bridge = "vmbr0";
        server.vms["105"] = "boot: order=sata0\nide2: local:iso/xp.iso,media=cdrom,size=600M\n"
                            "sata0: tank:vm-105-disk-0,size=40G\nsmbios1: uuid=1\n";
        std::string why;

        REQUIRE(!server.adopt(server.config(), "105", &why));
        REQUIRE(Text::contains(why, "--bridge first"));

        const auto config = server.setUp(server.config(), &why);

        REQUIRE_MESSAGE(config, why);
        server.changes.clear();

        for (const char* wrong : { "", "5", "105,x", "105 --onboot", "106" })
        {
            REQUIRE(!server.adopt(*config, wrong, &why));
        }

        server.pooled = "105";
        REQUIRE(!server.adopt(*config, "105", &why));
        REQUIRE(Text::contains(why, "take it out of the pool"));
        REQUIRE(server.changes.empty());
        server.pooled.clear();

        const auto made = server.adopt(*config, "105", &why);

        REQUIRE_MESSAGE(made, why);
        REQUIRE(AgentConfig::fromJson(*made, &why)->vms.manageOthers);
        UPDRAFT_COMPARE(server.changes, (std::vector<std::string>
        {
            "pveum role add UpdraftKept --privs VM.Audit VM.PowerMgmt VM.Snapshot",
            "pveum role add UpdraftLook --privs Datastore.Audit",
            "pveum acl modify /vms/105 --users agent@pve --roles UpdraftKept",
            "pveum acl modify /storage/tank --users agent@pve --roles UpdraftLook", "qm set 105 --onboot 1"
        }));
    }

    // VMs that build get a bridge of their own, out to the internet and to nothing at home.
    void aNetworkForBuilds()
    {
        ProxmoxSetupServer server;
        server.o.bridge = "vmbr0";

        server.put("dnsmasq", "");

        std::string why;
        ProxmoxBuildNet::Options o;
        o.bridge = "vmbr2";
        o.address = "10.30.0.1/24";
        o.natOut = "vmbr0";
        o.reach = "192.168.1.5:8443";
        o.interfaces = server.o.interfaces;
        o.scripts = server.dir.path();
        o.sysNet = server.o.sysNet;
        o.dnsmasq = server.o.dnsmasq;

        REQUIRE((!builds(&server, o, server.config(), &why) && Text::contains(why, "--bridge first")));

        const auto config = server.setUp(server.config(), &why);

        REQUIRE_MESSAGE(config, why);
        server.changes.clear();

        const std::string before = server.interfaces();

        for (int wrong = 0; wrong < 9; ++wrong)
        {
            ProxmoxBuildNet::Options bad = o;

            (wrong == 0   ? bad.bridge
             : wrong == 1 ? bad.address
             : wrong == 2 ? bad.natOut
             : wrong == 3 ? bad.reach
             : wrong == 4 ? bad.dns
             : wrong == 5 ? bad.dnsmasq
             : wrong == 6 ? bad.reach
                          : bad.bridge) = wrong == 6   ? "192.168.1.5"
                                          : wrong == 7 ? "vmbr0"
                                          : wrong == 8 ? "vmbr2; reboot"
                                                       : "x y";
            REQUIRE_MESSAGE((!builds(&server, bad, *config, &why) && !why.empty()), wrong);
        }

        ProxmoxBuildNet::Options home = o;
        home.address = "192.168.1.77/24"; // that is where the people are

        REQUIRE((!builds(&server, home, *config, &why) && Text::contains(why, "in use")));
        server.version = "pve-manager/7.4-3/x\n";
        REQUIRE((!builds(&server, o, *config, &why) && Text::contains(why, "8 or newer")));
        server.version = "pve-manager/9.3.1/x\n";
        REQUIRE((server.changes.empty() && server.interfaces() == before));

        const auto made = builds(&server, o, *config, &why);

        REQUIRE_MESSAGE(made, why);
        UPDRAFT_COMPARE(server.changes,
                        (std::vector<std::string>
                        {
                            "ifup vmbr2", "pveum role modify UpdraftNet --privs SDN.Use",
                            "pveum acl modify /sdn/zones/localnetwork/vmbr2 --users agent@pve --roles UpdraftNet",
                            "pveum role add UpdraftGuest --privs VM.GuestAgent.Audit VM.GuestAgent.FileWrite",
                            "pveum acl modify /pool/updraft --users agent@pve --roles UpdraftGuest"
                        }));
        REQUIRE(Text::contains(server.interfaces(), "iface vmbr2 inet static\n\taddress 10.30.0.1/24"));
        REQUIRE(Text::contains(server.interfaces(), "\tpost-up   sh " + server.dir.filePath("updraft-vmbr2") + " up"));
        UPDRAFT_COMPARE((*Json::parse(*made))["vms"]["networks"]["builds"]["proxmox"].asString(), std::string("vmbr2"));
        UPDRAFT_COMPARE((*Json::parse(*made))["vms"]["networks"]["lab"]["proxmox"].asString(), std::string("vmbr0"));

        const std::string script = *Fs::readFile(server.dir.filePath("updraft-vmbr2"), 1 << 16);
        const std::size_t reach = script.find("-A $chain-OUT -d 192.168.1.5 -p tcp --dport 8443 -j ACCEPT");

        REQUIRE(!Text::contains(script, "@B"));
        REQUIRE((reach != std::string::npos && reach < script.find("-d 192.168.0.0/16 -j DROP")));

        if (const char* keep = std::getenv("UPDRAFT_BUILD_NET_SCRIPT")) // for a trial on a real Linux
        {
            REQUIRE(Fs::writeFileAtomic(keep, script));
        }
    }

    // Run again it keeps the token, adds nothing twice and gives the same config.
    void runsAgain()
    {
        ProxmoxSetupServer server;

        server.isolated();

        std::string why;
        const auto first = server.setUp(server.config(), &why);

        REQUIRE_MESSAGE(first, why);

        const std::string net = server.interfaces();

        server.changes.clear();

        const auto second = server.setUp(*first, &why);

        REQUIRE_MESSAGE(second, why);
        UPDRAFT_COMPARE(*second, *first);
        UPDRAFT_COMPARE(server.interfaces(), net);
        UPDRAFT_COMPARE(server.tokensMade, 1);

        for (const std::string& l : server.changes)
        {
            REQUIRE_MESSAGE((l.starts_with("pveum role modify") || l.starts_with("pveum acl modify")), l);
        }

        // with a config that does not hold the token: only when told to replace it
        REQUIRE(!server.setUp(server.config(), &why));
        REQUIRE_MESSAGE(Text::contains(why, "--new-token"), why);
        server.o.newToken = true;

        const auto third = server.setUp(server.config(), &why);

        REQUIRE_MESSAGE(third, why);
        REQUIRE(Text::contains(*third, "0000aaaa-0002"));
        REQUIRE(server.did("pveum user token remove agent@pve updraft"));
    }

    // An isolated bridge with NAT and the boot server on it.
    void makesAnIsolatedBridge()
    {
        ProxmoxSetupServer server;

        server.isolated();

        std::string why;
        const auto made = server.setUp(server.config(), &why);

        REQUIRE_MESSAGE(made, why);
        UPDRAFT_COMPARE(server.changes.front(), std::string("ifup vmbr1"));
        UPDRAFT_COMPARE(
            server.interfaces(),
            "auto lo\niface lo inet loopback\n"
            "\nauto vmbr1\niface vmbr1 inet static\n\taddress 10.20.0.1/24\n\tbridge-ports none\n\tbridge-stp off\n\tbridge-fd 0\n"
            "\tpost-up   echo 1 > /proc/sys/net/ipv4/ip_forward\n"
            "\tpost-up   iptables -t nat -A POSTROUTING -s '10.20.0.0/24' -o vmbr0 -j MASQUERADE\n"
            "\tpost-down iptables -t nat -D POSTROUTING -s '10.20.0.0/24' -o vmbr0 -j MASQUERADE\n");
        UPDRAFT_COMPARE(*Fs::readFile(server.o.interfaces + ".before-updraft", 1000),
                        std::string("auto lo\niface lo inet loopback\n"));

        const Json parsed = (*Json::parse(*made))["netboot"];

        UPDRAFT_COMPARE(parsed["dhcp_range"].dump(), std::string(R"(["10.20.0.128","10.20.0.254"])"));
        UPDRAFT_COMPARE(parsed["dns"].dump(), std::string(R"(["192.168.1.1"])"));
        UPDRAFT_COMPARE(parsed["ipxe"]["efi"]["name"].asString(), std::string("ipxe-amd64.efi"));
        UPDRAFT_COMPARE(parsed["ipxe"].object().size(), std::size_t(3));
        UPDRAFT_COMPARE(*Fs::readFile(server.dir.filePath("state/downloads/ipxe-arm64.efi"), 100), std::string("arm"));
    }

    // Every refusal comes before the first change.
    void refusalsChangeNothing()
    {
        const std::vector<std::pair<std::string, std::function<void(ProxmoxSetupServer&)>>> cases =
        {
            {
                "--bridge must name",
                [](ProxmoxSetupServer& s)
                {
                    s.o.bridge = "vmbr1;reboot";
                }
            },
            {
                "--address makes one",
                [](ProxmoxSetupServer& s)
                {
                    s.o.address.clear();
                    s.o.natOut.clear();
                    s.o.netboot = false;
                }
            },
            {
                "private address",
                [](ProxmoxSetupServer& s)
                {
                    s.o.address = "8.8.8.8/24";
                }
            },
            {
                "private address",
                [](ProxmoxSetupServer& s)
                {
                    s.o.address = "10.20.0.0/24";
                }
            },
            {
                "--nat names",
                [](ProxmoxSetupServer& s)
                {
                    s.o.natOut = "vmbr1";
                }
            },
            {
                "no bridge vmbr7",
                [](ProxmoxSetupServer& s)
                {
                    s.o.natOut = "vmbr7";
                }
            },
            {
                "not a Proxmox VE server",
                [](ProxmoxSetupServer& s)
                {
                    s.o.pveDir += "x";
                }
            },
            {
                "certificate of its own",
                [](ProxmoxSetupServer& s)
                {
                    s.put("pve/nodes/pve1/pveproxy-ssl.pem", "x");
                }
            },
            {
                "does not take VM disks",
                [](ProxmoxSetupServer& s)
                {
                    s.storages = "Name Type Status\n";
                }
            },
            {
                "wait to be applied",
                [](ProxmoxSetupServer& s)
                {
                    s.put("interfaces.new", "x");
                }
            },
            {
                "not up",
                [](ProxmoxSetupServer& s)
                {
                    s.put("interfaces", "iface vmbr1 inet manual\n");
                }
            },
            {
                "in use here already (10.20.0.0/16)",
                [](ProxmoxSetupServer& s)
                {
                    s.routes += "10.20.0.0/16 dev vmbr0 \n";
                }
            },
            {
                "in use here already (10.20.0.77)",
                [](ProxmoxSetupServer& s)
                {
                    s.routes += "10.20.0.77 dev wg0 \n";
                }
            },
            {
                "has the port nic1",
                [](ProxmoxSetupServer& s)
                {
                    REQUIRE(Fs::makeDirs(s.dir.filePath("net/vmbr1/bridge")));
                    REQUIRE(Fs::makeDirs(s.dir.filePath("net/vmbr1/brif/nic1")));
                    s.o.natOut.clear();
                }
            },
            {
                "without NAT",
                [](ProxmoxSetupServer& s)
                {
                    REQUIRE(Fs::makeDirs(s.dir.filePath("net/vmbr1/bridge")));
                }
            },
            {
                "does not have the address",
                [](ProxmoxSetupServer& s)
                {
                    REQUIRE(Fs::makeDirs(s.dir.filePath("net/vmbr1/bridge")));
                    s.o.natOut.clear();
                    s.address = "4: vmbr1    inet 10.20.0.11/24 scope\n";
                }
            },
            {
                "apt install",
                [](ProxmoxSetupServer& s)
                {
                    REQUIRE(Fs::remove(s.o.dnsmasq));
                }
            },
            {
                "apt install",
                [](ProxmoxSetupServer& s)
                {
                    s.o.loaders += "x";
                }
            },
            {
                "not in this config",
                [](ProxmoxSetupServer& s)
                {
                    s.users.insert("agent@pve");
                    s.tokens.insert("updraft");
                }
            },
            {
                "max_vms",
                [](ProxmoxSetupServer&) {}
            }, // what the agent itself would refuse
        };

        for (const auto& [expect, spoil] : cases)
        {
            ProxmoxSetupServer server;

            server.isolated();
            spoil(server);

            const std::string before = server.interfaces();
            std::string why;
            Json config = *Json::parse(server.config());

            if (expect == "max_vms")
            {
                config.set("vms", Json().set("max_vms", 0));
            }

            REQUIRE_MESSAGE(!server.setUp(config.dump(), &why), expect);
            REQUIRE_MESSAGE(Text::contains(why, expect), (expect + " | " + why));
            REQUIRE_MESSAGE(server.changes.empty(), expect);
            UPDRAFT_COMPARE(server.interfaces(), before);
        }

        ProxmoxSetupServer server;
        std::string why;

        REQUIRE(!server.setUp("[]", &why));
        REQUIRE(!server.setUp("{", &why));
    }

    void dryRunAndFailure()
    {
        ProxmoxSetupServer server;

        server.isolated();
        server.o.dryRun = true;

        std::string why;

        REQUIRE_MESSAGE(server.setUp(server.config(), &why), why);
        REQUIRE(server.changes.empty());
        UPDRAFT_COMPARE(server.interfaces(), std::string("auto lo\niface lo inet loopback\n"));
        REQUIRE(std::ranges::find(server.log, "ifup vmbr1") != server.log.end());

        server.o.dryRun = false; // the bridge does not come up: the file is as it was, and nothing else was done
        server.failing = "ifup";
        REQUIRE(!server.setUp(server.config(), &why));
        UPDRAFT_COMPARE(why, std::string("ifup vmbr1: exit 1 (it broke)"));
        UPDRAFT_COMPARE(server.interfaces(), std::string("auto lo\niface lo inet loopback\n"));
        UPDRAFT_COMPARE(server.changes.size(), std::size_t(1));
    }

    void subnets()
    {
        const auto subnet = ProxmoxSetup::subnetFrom("192.168.7.200/24");

        REQUIRE(subnet);
        UPDRAFT_COMPARE(subnet->first + " " + subnet->last, std::string("192.168.7.1 192.168.7.127"));

        for (const char* bad :
        {
            "", "10.0.0.1", "10.0.0.1/8", "10.0.0.1/29", "10.0.0.255/24", "172.32.0.1/24", "10.0.0.1/24x", "10.0.0/24"
        })
        {
            REQUIRE_MESSAGE(!ProxmoxSetup::subnetFrom(bad), bad);
        }
    }

private:
    static std::optional<std::string> builds(ProxmoxSetupServer* server, const ProxmoxBuildNet::Options& o,
                                             const std::string& config, std::string* why)
    {
        const auto exec = [server](const std::string& p, const std::vector<std::string>& a)
        {
            return server->run(p, a);
        };

        const auto log = [](const std::string&) {};

        return ProxmoxBuildNet(o, exec, log).run(config, why);
    }
};

UPDRAFT_CASE(TstProxmoxSetup, usesABridge)
UPDRAFT_CASE(TstProxmoxSetup, adoptsOthersVms)
UPDRAFT_CASE(TstProxmoxSetup, aNetworkForBuilds)
UPDRAFT_CASE(TstProxmoxSetup, runsAgain)
UPDRAFT_CASE(TstProxmoxSetup, makesAnIsolatedBridge)
UPDRAFT_CASE(TstProxmoxSetup, refusalsChangeNothing)
UPDRAFT_CASE(TstProxmoxSetup, dryRunAndFailure)
UPDRAFT_CASE(TstProxmoxSetup, subnets)
