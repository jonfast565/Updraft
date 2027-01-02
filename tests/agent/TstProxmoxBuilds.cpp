// Build VMs on Proxmox (a stand-in here): linked copies, a word to the service in them, and that "gone" is said only
// of a VM the server was really asked about. Then the whole pool, with a GitHub that is made up, too.
#include "GitHubOrg.h"
#include "Proxmox.h"
#include "support/Test.h"
#include "updraft/agent_work/ProxmoxBuilds.h"
#include "updraft/base/Text.h"
#include "updraft/build_pool/Pool.h"

#include <algorithm>

using agent::ProxmoxBuilds;
using base::Text;
using Power = BuildHost::Power;
using namespace std::chrono_literals;

class TstProxmoxBuilds
{
public:
    void aLinkedCopy()
    {
        Proxmox server;

        template9000(&server);

        ProxmoxBuilds host = on(&server);
        std::string why;
        const std::string id = host.copy(kName, pool(), &why);

        REQUIRE_MESSAGE(!id.empty(), why);

        const std::string clone = server.line("POST /nodes/pve/qemu/9000/clone");

        REQUIRE_MESSAGE((Text::contains(clone, "full=0") && Text::contains(clone, "pool=updraft") &&
                         !Text::contains(clone, "storage=")), // Proxmox takes none for a linked one
                        clone);

        const auto& made = server.vms.at(105);

        REQUIRE((made.at("cores") == "4" && made.at("memory") == "8192" && made.at("onboot") == "0" &&
                 made.at("protection") == "0"));
        UPDRAFT_COMPARE(made.at("net0"), std::string("virtio,bridge=vmbr2")); // its address is Proxmox's to choose

        const auto found = host.find(kName);

        REQUIRE((found.id == id && found.power == Power::Off));
        UPDRAFT_COMPARE(host.start(id), std::string());
        REQUIRE((host.power(id) == Power::On && host.answers(id)));
        UPDRAFT_COMPARE(host.give(id, "c2VjcmV0"), std::string());
        REQUIRE(
            (server.written.at(105).first == ProxmoxBuilds::kUnixFile && server.written.at(105).second == "c2VjcmV0"));
        UPDRAFT_COMPARE(host.remove(id), std::string()); // running
        REQUIRE((host.power(id) == Power::Gone && host.find(kName).power == Power::Gone));
        UPDRAFT_COMPARE(host.freeGib(), std::int64_t(465));
    }

    void windowsHasItElsewhere()
    {
        Proxmox server;

        template9000(&server);
        server.vms.at(9000)["ostype"] = "win11";

        ProxmoxBuilds host = on(&server);
        std::string why;
        const std::string id = host.copy(kName, pool(), &why);

        REQUIRE((host.start(id).empty() && host.give(id, "c2VjcmV0").empty()));
        UPDRAFT_COMPARE(server.written.at(105).first, std::string(ProxmoxBuilds::kWindowsFile));
    }

    void whatIsNotKnown()
    {
        Proxmox server;

        template9000(&server);

        ProxmoxBuilds host = on(&server);
        std::string why;
        const std::string id = host.copy(kName, pool(), &why);

        server.failing = "/cluster/resources";
        REQUIRE((host.power(id) == Power::Unknown));
        server.failing = "GET /nodes/pve/qemu";
        REQUIRE((host.find(kName).power == Power::Unknown && host.power(id) == Power::Unknown));
        server.failing.clear();

        const auto all = server.vms;

        server.vms.clear(); // the token lost its rights: nothing is shown any more
        REQUIRE((host.find(kName).power == Power::Unknown && host.power(id) == Power::Unknown));
        server.vms = all;

        server.vms.at(105)["lock"] = "clone";
        REQUIRE((host.find(kName).power == Power::Unknown));
        server.vms.at(105).erase("lock");
        server.add(106, server.vms.at(105)); // two of one name
        REQUIRE((host.find(kName).power == Power::Unknown));

        server.failing = "/storage/";
        UPDRAFT_COMPARE(host.freeGib(), std::int64_t(-1));
    }

    // Somebody deleted it by hand, and the number went to a VM of theirs.
    void aNumberUsedAgain()
    {
        Proxmox server;

        template9000(&server);

        ProxmoxBuilds host = on(&server);
        std::string why;
        const std::string id = host.copy(kName, pool(), &why);

        server.add(105, { { "name", "files" }, { "smbios1", "uuid=77777777-1111-2222-3333-444444444444" } });
        REQUIRE((host.power(id) == Power::Gone));
        REQUIRE((!host.remove(id).empty() && !host.start(id).empty() && !host.give(id, "x").empty()));
        REQUIRE((server.vms.contains(105) && server.vms.at(105).at("name") == "files"));
    }

    void whatCannotBeCopied()
    {
        Proxmox server;

        template9000(&server);

        ProxmoxBuilds host = on(&server);
        std::string why;
        PoolSettings other = pool();
        other.templateName = "nobody";

        REQUIRE((host.copy(kName, other, &why).empty() && Text::contains(why, "settings")));
        server.vms.at(9000).erase("template");
        REQUIRE((host.copy(kName, pool(), &why).empty() && Text::contains(why, "made a template")));
        REQUIRE(!server.changed());
    }

    // Ten jobs, two at a time, and the agent starts anew after every third round.
    void theWholePool()
    {
        Proxmox server;

        template9000(&server);
        server.add(200, { { "name", "files" }, { "smbios1", "uuid=77777777-1111-2222-3333-444444444444" } });

        GitHubOrg org;
        ProxmoxBuilds host = on(&server);
        GitHubRunners runners = org.client();
        std::string disk = "{\"vms\":[],\"pools\":{}}";
        int finished = 0;
        std::size_t most = 0;

        for (int i = 0; i < 400 && finished < 10; ++i)
        {
            Pool::Host agent
            {
                [&](const std::string& text)
                {
                    disk = text;
                    return true;
                },
                [&]
                {
                    return org.clock;
                },
                [](const std::string&, const std::string&) {},
                {}
            };

            Pool pools(host, runners, std::move(agent), *PoolRecord::fromJson(disk));
            for (int k = 0; k < 3; ++k)
            {
                org.clock += 11s;
                pools.round({ { "linux", pool() } });
                most = std::max(most, server.vms.size());
                finished += work(&server, &org);
            }
        }

        UPDRAFT_COMPARE(finished, 10);
        UPDRAFT_COMPARE(most, std::size_t(4)); // the template, the files, two builds
        REQUIRE((server.vms.contains(9000) && server.vms.contains(200)));
        REQUIRE(PoolRecord::fromJson(disk)->pools.at("linux").failed == 0);
        REQUIRE(!Text::contains(disk, "c2VjcmV0")); // the registration is written down nowhere
    }

private:
    static constexpr const char* kName = "build-linux-0123456789ab";

    static PoolSettings pool()
    {
        PoolSettings p;
        p.templateName = "build-debian";
        p.network = "builds";
        p.atOnce = 2;
        p.cpus = 4;
        p.memoryMib = 8192;
        p.organization = "my-org";
        p.runnerGroup = "basement";
        p.labels = { "basement-linux" };

        return p;
    }

    static void template9000(Proxmox* server)
    {
        server->add(9000,
        {
            { "name", "build-debian" },
            { "template", "1" },
            { "ostype", "l26" },
            { "onboot", "1" },
            { "protection", "1" },
            { "net0", "virtio=BC:24:11:00:00:01,bridge=vmbr0" },
            { "smbios1", "uuid=99999999-1111-2222-3333-444444444445" }
        });
    }

    static ProxmoxBuilds on(Proxmox* server)
    {
        VmSettings settings;
        settings.proxmox = Proxmox::server();
        settings.templates["build-debian"] = "9000";
        settings.networks["builds"].places["proxmox"] = "vmbr2";

        const auto send = [server](const std::string& m, const std::string& p, const ProxmoxApi::Form& f)
        {
            return server->run(m, p, f);
        };

        return { settings, send, {}, [](int) {} };
    }

    // What the VMs and GitHub do by themselves: a runner that has its registration gets a job, and is done at the next
    // look.
    static int work(Proxmox* server, GitHubOrg* org)
    {
        int done = 0;

        for (auto& [vmid, state] : server->states)
        {
            if (!server->vms.contains(vmid) || !server->written.contains(vmid) || state["status"] != "running")
            {
                continue;
            }

            const std::string name = server->vms.at(vmid).at("name");
            for (auto it = org->runners.begin(); it != org->runners.end(); ++it)
            {
                if (it->second.name != name)
                {
                    continue;
                }

                if (it->second.busy)
                {
                    org->runners.erase(it);
                    server->written.erase(vmid);
                    state["status"] = "stopped";
                    ++done;
                    break;
                }

                it->second.busy = true;
            }
        }

        return done;
    }
};

UPDRAFT_CASE(TstProxmoxBuilds, aLinkedCopy)
UPDRAFT_CASE(TstProxmoxBuilds, windowsHasItElsewhere)
UPDRAFT_CASE(TstProxmoxBuilds, whatIsNotKnown)
UPDRAFT_CASE(TstProxmoxBuilds, aNumberUsedAgain)
UPDRAFT_CASE(TstProxmoxBuilds, whatCannotBeCopied)
UPDRAFT_CASE(TstProxmoxBuilds, theWholePool)
