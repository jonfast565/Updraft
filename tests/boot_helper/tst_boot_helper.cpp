// The boot helper without root: a stand-in for dnsmasq, peers as the test says, and a computer in a temporary folder for the setup.
#include "HelperRig.h"
#include "MacProgram.h"
#include "Test.h"
#include "TestLoop.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Process.h"
#include "updraft/base/Text.h"
#include "updraft/boot_helper/BootHelper.h"
#include "updraft/boot_helper/HelperSetup.h"
#include "updraft/boot_net/HelperWire.h"
#include "updraft/ipc/AsyncClient.h"
#include "updraft/ipc/Client.h"
#include "updraft/ipc/ServerCheck.h"

#include <set>
#include <string>
#include <vector>

using namespace updraft;
using namespace updraft::boot_helper;
using test::kUser;
using test::Rig;
using test::write;
using base::Fs;
using base::Json;
using boot_net::DnsmasqProgram;
using boot_net::HelperWire;

namespace
{

// An agent, as far as the helper can see.
struct Agent
{
    ipc::AsyncClient client{ test::TestLoop::loop() };
    std::vector<std::pair<std::string, Json>> events;
    bool closed = false;

    explicit Agent(const Rig& r)
    {
        client.onEvent(
            [this](const std::string& n, const Json& p)
            {
                events.emplace_back(n, p);
            });
        client.onClosed(
            [this]
            {
                closed = true;
            });
        std::string why;
        REQUIRE_MESSAGE(client.connect(r.o.places.socket, &why), why);
    }

    ipc::Reply call(const std::string& method, const Json& params = Json::Object())
    {
        std::optional<ipc::Reply> reply;
        client.call(method, params,
                    [&](ipc::Reply r)
                    {
                        reply = std::move(r);
                    });
        REQUIRE(test::Wait::waitFor(
            [&]
            {
                return reply.has_value();
            },
            10000));
        return *reply;
    }

    bool saw(const std::string& event) const
    {
        return std::any_of(events.begin(), events.end(),
                           [&](const auto& e)
                           {
                               return e.first == event;
                           });
    }
};

Json hosts(const std::string& text)
{
    return *Json::parse(text);
}

// A computer to install on. Its launchd only writes down what it is asked.
struct Computer : MacProgram
{
    test::TempDir dir;
    std::set<std::string> open;
    std::set<std::int64_t> readers; // with whose rights files were read
    std::vector<std::string> ran, said;
    bool starts = true, yes = true;
    HelperSetup::System s;
    HelperSetup::Request r;

    Computer()
    {
        s.places.folder = dir.filePath("folder");
        s.places.work = dir.filePath("work");
        s.places.serviceFile = dir.filePath("service.plist");
        s.places.logFile = dir.filePath("log");
        s.places.safe = [this](const std::string& p)
        {
            return !open.contains(p);
        };

        DnsmasqProgram::Places places;
        places.system = { dir.filePath("none") };
        places.folder = dir.filePath("copy");
        places.others = { dir.filePath("brew") };
        places.safe = s.places.safe;
        open.insert(dir.filePath("brew"));
        s.programs = DnsmasqProgram(places);
        s.self = dir.filePath("self");
        s.run = [this](const std::vector<std::string>& c)
        {
            ran.push_back(base::Text::join(c, " "));
            return starts || ran.back().find("bootstrap") == std::string::npos;
        };

        s.uidOf = [](const std::string& u)
        {
            return u == "jon"    ? std::optional<std::int64_t>(kUser)
                   : u == "root" ? std::optional<std::int64_t>(0)
                                 : std::nullopt;
        };

        s.readAs = [this](std::int64_t uid, const std::string& p, std::string* why)
        {
            readers.insert(uid);
            return Fs::readRegular(p, 1000, why);
        };

        s.ask = [this](const std::string&)
        {
            return yes;
        };

        s.say = [this](const std::string& l)
        {
            said.push_back(l);
        };

        s.carries = [](const std::string&, const std::string& a)
        {
            return a == "10.0.0.20";
        };

        write(s.self, program({ "/usr/lib/libSystem.B.dylib" }), 0755);
        write(dir.filePath("brew"), program({ "/usr/lib/libSystem.B.dylib" }), 0755);
        write(dir.filePath("ipxe.efi"), "loader");
        r.network = *Json::parse(R"({"interface":"en0","address":"10.0.0.20","dhcp":"proxy"})");
        r.user = "jon";
        r.iPxeEfi = dir.filePath("ipxe.efi");
    }

    std::string install()
    {
        std::string why;
        return HelperSetup(s).install(r, &why) ? std::string() : why;
    }

    bool nothingLeft() const
    {
        return !Fs::existsAny(s.places.folder) && !Fs::existsAny(s.places.work) &&
               !Fs::existsAny(s.places.serviceFile) && !Fs::existsAny(dir.filePath("copy"));
    }

    std::string all() const { return base::Text::join(said, "\n"); }
};

} // namespace

class TstBootHelper
{
public:
    void servesItsAgent()
    {
        Rig rig;
        rig.start();
        Agent agent(rig);
        boot_net::BootNetwork n;
        std::string why;
        REQUIRE_MESSAGE(HelperWire::readNetwork(agent.call("network").result, &n, &why), why);
        REQUIRE(n == rig.o.config.network);
        REQUIRE(!rig.helper->serving()); // nothing until it is asked for
        const auto first = agent.call("serve", HelperWire::hosts({ { "52:54:00:aa:bb:cc", "web01" } }));
        REQUIRE_MESSAGE((!first.failed() && first.result["problem"].isNull()), first.error);
        UPDRAFT_COMPARE(rig.hosts(), std::string("52:54:00:aa:bb:cc,web01\n"));
        REQUIRE(test::Wait::waitFor(
            [&]
            {
                return agent.saw("lease");
            },
            5000));
        UPDRAFT_COMPARE(HelperWire::readLease(agent.events[0].second)->address, std::string("10.0.0.7"));
        const auto pid = rig.pid();
        REQUIRE(!agent.call("serve", HelperWire::hosts({})).failed());
        UPDRAFT_COMPARE(rig.hosts(), std::string());
        UPDRAFT_COMPARE(rig.pid(), pid); // the same dnsmasq
        REQUIRE(!agent.call("stop").failed());
        REQUIRE(!base::Process::isAlive(pid));
    }

    void dhcpEndsWithTheAgent()
    {
        Rig rig;
        rig.start();
        std::int64_t pid = 0;

        {
            Agent agent(rig);
            REQUIRE(!agent.call("serve", HelperWire::hosts({})).failed());
            pid = rig.pid();
            REQUIRE(base::Process::isAlive(pid));
        }

        REQUIRE(test::Wait::waitFor(
            [&]
            {
                return !rig.helper->serving();
            },
            5000));
        REQUIRE(!base::Process::isAlive(pid));
        Agent next(rig); // and the next one is let in
        REQUIRE(!next.call("network").failed());
    }

    void onlyOneAccountAndOneAgent()
    {
        Rig rig;
        rig.start();
        UPDRAFT_COMPARE(test::Perm::modeFromPermissions(test::File::permissions(rig.o.places.socket)) & 0077, 0);

        for (const std::int64_t other : { std::int64_t(0), kUser + 1, std::int64_t(-1) })
        {
            rig.peer = other;
            Agent stranger(rig);
            REQUIRE(stranger.call("network").failed());
            REQUIRE(stranger.closed);
        }

        rig.peer = kUser;
        Agent agent(rig);
        REQUIRE(!agent.call("serve", HelperWire::hosts({})).failed());
        Agent second(rig);
        REQUIRE(second.call("stop").failed());
        REQUIRE(rig.helper->serving()); // and its leaving ends nothing
    }

    void requestsAreRefusedWhole()
    {
        Rig rig;
        rig.start();
        Agent agent(rig);
        std::vector<boot_net::BootHost> many;

        for (int i = 0; i < 65; ++i)
        {
            many.push_back(
            {
                std::string("52:54:00:aa:bb:") + "0123456789abcdef"[i / 16] + "0123456789abcdef"[i % 16],
                "h" + std::to_string(i)
            });
        }

        for (
            const Json& bad :
            {
                Json(Json::Object()), hosts(R"({"hosts":[],"path":"/etc/passwd"})"),
                hosts(R"({"hosts":[{"mac":"52:54:00:aa:bb:cc","hostname":"a","file":"x"}]})"),
                hosts(
                    R"({"hosts":[{"mac":"52:54:00:aa:bb:cc","hostname":"ok"},{"mac":"52:54:00:aa:bb:cd","hostname":"a\nport=53"}]})"),
                hosts(R"({"hosts":[{"mac":"52-54-00-aa-bb-cc","hostname":"a"}]})"),
                hosts(
                    R"({"hosts":[{"mac":"52:54:00:aa:bb:cc","hostname":"a"},{"mac":"52:54:00:aa:bb:cc","hostname":"b"}]})"),
                HelperWire::hosts(many)
            })
        {
            REQUIRE(agent.call("serve", bad).failed());
        }

        many.pop_back();
        REQUIRE(!rig.helper->serving());
        REQUIRE(agent.call("network", hosts(R"({"a":1})")).failed());
        REQUIRE(agent.call("install").failed());
        REQUIRE(!agent.call("serve", HelperWire::hosts(many)).failed());
    }

    void saysWhyDnsmasqDoesNotRun()
    {
        Rig rig;
        rig.open.insert(rig.dir.filePath("dnsmasq")); // root must not run it
        rig.start();
        Agent agent(rig);
        UPDRAFT_COMPARE(agent.call("serve", HelperWire::hosts({})).result["problem"].asString(),
                        std::string("dnsmasq"));
        rig.open.clear();
        write(rig.o.places.files() + "/ipxe.efi", "another");
        UPDRAFT_COMPARE(agent.call("serve", HelperWire::hosts({})).result["problem"].asString(), std::string("file"));
        write(rig.o.places.files() + "/ipxe.efi", "loader");
        rig.dnsmasq("echo 'failed to bind DHCP server socket: Address already in use'\nexit 2");
        const auto taken = agent.call("serve", HelperWire::hosts({})).result;
        REQUIRE_MESSAGE(taken["detail"].asString().find("already in use") != std::string::npos, taken.dump());
        REQUIRE(!rig.helper->serving());
        rig.dnsmasq("sleep 1\nexit 3");
        REQUIRE(agent.call("serve", HelperWire::hosts({})).result["problem"].isNull());
        REQUIRE(test::Wait::waitFor(
            [&]
            {
                return agent.saw("stopped");
            },
            10000));
        REQUIRE(!rig.helper->serving());
        rig.dnsmasq("exec sleep 60");
        REQUIRE(agent.call("serve", HelperWire::hosts({})).result["problem"].isNull());
        REQUIRE(rig.helper->serving());
    }

    void theConfigIsRootsAlone()
    {
        Rig rig;
        std::string why;
        REQUIRE(!HelperConfig::load(rig.o.places, &why));
        write(rig.o.places.config(), rig.o.config.toJson().dump());
        const auto c = HelperConfig::load(rig.o.places, &why);
        REQUIRE_MESSAGE(c, why);
        REQUIRE((c->uid == kUser && c->network == rig.o.config.network));
        rig.open.insert(rig.o.places.config());
        REQUIRE(!HelperConfig::load(rig.o.places, &why));
        REQUIRE(why.find("no administrators") != std::string::npos);
        const std::string good = rig.o.config.toJson().dump();

        const std::string id = std::to_string(kUser);
        const std::vector<std::pair<std::string, std::string>> changes =
        {
            {
                id,
                "0"
            },
            {
                id,
                "\"" + id + "\""
            },
            {
                "\"proxy\"",
                "\"none\""
            },
            {
                "\"uid\"",
                "\"dnsmasq\":\"/tmp/x\",\"uid\""
            },
            {
                "\"interface\"",
                "\"conf\":1,\"interface\""
            }
        };

        for (const auto& [from, to] : changes)
        {
            HelperConfig bad;
            REQUIRE_MESSAGE(!HelperConfig::read(*Json::parse(base::Text::replaceAll(good, from, to)), &bad, &why), to);
        }
    }

    void onlyRootMayServeTheHelpersSocket()
    {
        ipc::Peer me, root;
        me.known = root.known = me.sameUser = root.admin = true;
        REQUIRE(!ipc::ServerCheck::refusal(ipc::Client::bootHelperName(), me).empty());
        UPDRAFT_COMPARE(ipc::ServerCheck::refusal(ipc::Client::bootHelperName(), root), std::string());
        REQUIRE(!ipc::ServerCheck::isSystemAgent(ipc::Client::bootHelperName(), root));
    }

    void installsAndLeavesNothing()
    {
        Computer c;
        UPDRAFT_COMPARE(c.install(), std::string());
        std::string why;
        const auto config = HelperConfig::load(c.s.places, &why);
        REQUIRE_MESSAGE(config, why);
        UPDRAFT_COMPARE(config->uid, kUser);
        UPDRAFT_COMPARE(config->network.ipxeEfi.sha256, base::Crypto::sha256Hex("loader"));
        UPDRAFT_COMPARE(*Fs::readFile(c.s.places.files() + "/ipxe.efi", 100), std::string("loader"));
        UPDRAFT_COMPARE(c.s.programs.find(""), c.s.programs.copyPath());

        for (const char* part : { "en0, 10.0.0.20", "Account:  jon", "SHA-256", "will decide what machines" })
        {
            REQUIRE_MESSAGE(c.all().find(part) != std::string::npos, part);
        }

        REQUIRE((c.readers == std::set<std::int64_t>{ kUser }));
        const std::string plist = *Fs::readFile(c.s.places.serviceFile, 10000);
        REQUIRE(plist.find("com.updraft.boot-helper") != std::string::npos);
        REQUIRE(plist.find("AbandonProcessGroup") == std::string::npos);
        REQUIRE(HelperSetup::systemdUnit(c.s.places).find("KillMode") == std::string::npos);
        REQUIRE(HelperSetup(c.s).status());
        REQUIRE_MESSAGE(HelperSetup(c.s).uninstall(&why), why);
        REQUIRE(c.nothingLeft());
        REQUIRE(!HelperSetup(c.s).status());
    }

    void aNoOrAFailureLeavesNothing()
    {
        Computer c;
        c.yes = false;
        UPDRAFT_COMPARE(c.install(), std::string("nothing was changed"));
        REQUIRE((c.nothingLeft() && c.ran.empty()));
        c.yes = true;
        c.open.insert(c.s.places.folder); // others could change it
        REQUIRE(c.install().find("removed again") != std::string::npos);
        REQUIRE(c.nothingLeft());
        c.open.erase(c.s.places.folder);
        c.starts = false;
        REQUIRE(c.install().find("launchd did not start") != std::string::npos);
        REQUIRE(c.nothingLeft());
    }

    void aFailedRenewalKeepsTheOldOne()
    {
        Computer c;
        UPDRAFT_COMPARE(c.install(), std::string());
        const std::string config = *Fs::readFile(c.s.places.config(), 10000);
        write(c.dir.filePath("ipxe.efi"), "another loader");
        int tries = 0; // the new one never starts, the old one does
        c.s.run = [&](const std::vector<std::string>& w)
        {
            return w[1] != "bootstrap" || ++tries > 10;
        };

        const std::string why = c.install();
        REQUIRE_MESSAGE(why.find("from before runs again") != std::string::npos, why);
        UPDRAFT_COMPARE(*Fs::readFile(c.s.places.config(), 10000), config);
        UPDRAFT_COMPARE(*Fs::readFile(c.s.places.files() + "/ipxe.efi", 100), std::string("loader"));
        REQUIRE((Fs::existsAny(c.s.places.serviceFile) && Fs::existsAny(c.s.programs.copyPath()) &&
                 !Fs::existsAny(c.s.places.folder + ".before")));
    }

    void whatIsNotInstalled()
    {
        const auto refused = [](const std::function<void(Computer&)>& change, const std::string& reason)
        {
            Computer c;
            change(c);
            const std::string why = c.install();
            REQUIRE_MESSAGE(why.find(reason) != std::string::npos, why);
            REQUIRE((c.nothingLeft() && c.ran.empty()));
        };

        refused(
            [](Computer& c)
            {
                c.r.user = "root";
            },
            "needs no helper");
        refused(
            [](Computer& c)
            {
                c.r.user = "nobody-here";
            },
            "no account");
        refused(
            [](Computer& c)
            {
                c.r.network.set("dhcp", "none");
            },
            "nothing to do as root");
        refused(
            [](Computer& c)
            {
                c.r.network.set("address", "10.0.0.21");
            },
            "does not carry");
        refused(
            [](Computer& c)
            {
                c.r.iPxeEfi.clear();
            },
            "ipxe must pin");
        refused(
            [](Computer& c)
            {
                c.r.iPxeArm64 = c.r.iPxeEfi;
            },
            "rename one");
        refused(
            [](Computer& c)
            {
                write(c.s.self, MacProgram::program({ "/opt/homebrew/lib/libx.dylib" }));
            },
            "must not run as root");
        refused(
            [](Computer& c)
            {
                write(c.dir.filePath("brew"), MacProgram::program({ "/opt/homebrew/lib/libx.dylib" }));
            },
            "libx");
    }

    void statusNamesWhatIsOld()
    {
        Computer c;
        UPDRAFT_COMPARE(c.install(), std::string());
        c.said.clear();
        write(c.dir.filePath("brew"), MacProgram::program({ "/usr/lib/libc.dylib" }));
        write(c.s.self, MacProgram::program({ "/usr/lib/libc.dylib" }));
        HelperSetup(c.s).status();
        REQUIRE(c.all().find("dnsmasq is older") != std::string::npos);
        REQUIRE(c.all().find("another version") != std::string::npos);
        UPDRAFT_COMPARE(c.install(), std::string()); // which renews both
        c.said.clear();
        HelperSetup(c.s).status();
        REQUIRE(c.all().find("install again") == std::string::npos);
    }

    void theCopyStaysForASystemsAgent()
    {
        Computer c;
        UPDRAFT_COMPARE(c.install(), std::string());
        c.s.agentIsSystems = true;
        std::string why;
        REQUIRE(HelperSetup(c.s).uninstall(&why));
        REQUIRE(Fs::existsAny(c.s.programs.copyPath()));
    }
};

UPDRAFT_CASE(TstBootHelper, servesItsAgent)
UPDRAFT_CASE(TstBootHelper, dhcpEndsWithTheAgent)
UPDRAFT_CASE(TstBootHelper, onlyOneAccountAndOneAgent)
UPDRAFT_CASE(TstBootHelper, requestsAreRefusedWhole)
UPDRAFT_CASE(TstBootHelper, saysWhyDnsmasqDoesNotRun)
UPDRAFT_CASE(TstBootHelper, theConfigIsRootsAlone)
UPDRAFT_CASE(TstBootHelper, onlyRootMayServeTheHelpersSocket)
UPDRAFT_CASE(TstBootHelper, installsAndLeavesNothing)
UPDRAFT_CASE(TstBootHelper, aNoOrAFailureLeavesNothing)
UPDRAFT_CASE(TstBootHelper, aFailedRenewalKeepsTheOldOne)
UPDRAFT_CASE(TstBootHelper, whatIsNotInstalled)
UPDRAFT_CASE(TstBootHelper, statusNamesWhatIsOld)
UPDRAFT_CASE(TstBootHelper, theCopyStaysForASystemsAgent)
