// The boot helper without root: a stand-in for dnsmasq, peers as the test says, and a computer in a temporary folder
// for the setup.
#include "../boot_net/MacProgram.h"
#include "Computer.h"
#include "Rig.h"
#include "StandInAgent.h"
#include "support/Test.h"
#include "support/Wait.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Process.h"
#include "updraft/base/Text.h"
#include "updraft/boot_helper/BootHelper.h"
#include "updraft/boot_helper/HelperSetup.h"
#include "updraft/boot_net/HelperWire.h"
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
using boot_net::HelperWire;

namespace
{

Json hosts(const std::string& text)
{
    return *Json::parse(text);
}

}

class TstBootHelper
{
public:
    void servesItsAgent()
    {
        Rig rig;

        rig.start();

        StandInAgent agent(rig);
        boot_net::BootNetwork network;
        std::string why;

        REQUIRE_MESSAGE(HelperWire::readNetwork(agent.call("network").result, &network, &why), why);
        REQUIRE(network == rig.o.config.network);
        REQUIRE(!rig.helper->serving()); // nothing until it is asked for

        const auto first = agent.call("serve", HelperWire::hosts({ { "52:54:00:aa:bb:cc", "web01" } }));

        REQUIRE_MESSAGE((!first.failed() && first.result["problem"].isNull()), first.error);
        UPDRAFT_COMPARE(rig.hosts(), std::string("52:54:00:aa:bb:cc,web01\n"));

        const auto done = [&]
        {
            return agent.saw("lease");
        };

        REQUIRE(test::Wait::waitFor(done, 5000));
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
            StandInAgent agent(rig);

            REQUIRE(!agent.call("serve", HelperWire::hosts({})).failed());
            pid = rig.pid();
            REQUIRE(base::Process::isAlive(pid));
        }

        const auto done = [&]
        {
            return !rig.helper->serving();
        };

        REQUIRE(test::Wait::waitFor(done, 5000));
        REQUIRE(!base::Process::isAlive(pid));

        StandInAgent next(rig); // and the next one is let in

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

            StandInAgent stranger(rig);

            REQUIRE(stranger.call("network").failed());
            REQUIRE(stranger.closed);
        }

        rig.peer = kUser;

        StandInAgent agent(rig);

        REQUIRE(!agent.call("serve", HelperWire::hosts({})).failed());

        StandInAgent second(rig);

        REQUIRE(second.call("stop").failed());
        REQUIRE(rig.helper->serving()); // and its leaving ends nothing
    }

    void requestsAreRefusedWhole()
    {
        Rig rig;

        rig.start();

        StandInAgent agent(rig);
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

        StandInAgent agent(rig);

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

        const auto done = [&]
        {
            return agent.saw("stopped");
        };

        REQUIRE(test::Wait::waitFor(done, 10000));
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

        const auto config = HelperConfig::load(rig.o.places, &why);

        REQUIRE_MESSAGE(config, why);
        REQUIRE((config->uid == kUser && config->network == rig.o.config.network));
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
        ipc::Peer me;
        ipc::Peer root;
        me.known = root.known = me.sameUser = root.admin = true;

        REQUIRE(!ipc::ServerCheck::refusal(ipc::Client::bootHelperName(), me).empty());
        UPDRAFT_COMPARE(ipc::ServerCheck::refusal(ipc::Client::bootHelperName(), root), std::string());
        REQUIRE(!ipc::ServerCheck::isSystemAgent(ipc::Client::bootHelperName(), root));
    }

    void installsAndLeavesNothing()
    {
        Computer computer;

        UPDRAFT_COMPARE(computer.install(), std::string());

        std::string why;
        const auto config = HelperConfig::load(computer.s.places, &why);

        REQUIRE_MESSAGE(config, why);
        UPDRAFT_COMPARE(config->uid, kUser);
        UPDRAFT_COMPARE(config->network.ipxeEfi.sha256, base::Crypto::sha256Hex("loader"));
        UPDRAFT_COMPARE(*Fs::readFile(computer.s.places.files() + "/ipxe.efi", 100), std::string("loader"));
        UPDRAFT_COMPARE(computer.s.programs.find(""), computer.s.programs.copyPath());

        for (const char* part : { "en0, 10.0.0.20", "Account:  jon", "SHA-256", "will decide what machines" })
        {
            REQUIRE_MESSAGE(computer.all().find(part) != std::string::npos, part);
        }

        REQUIRE((computer.readers == std::set<std::int64_t>{ kUser }));

        const std::string plist = *Fs::readFile(computer.s.places.serviceFile, 10000);

        REQUIRE(plist.find("com.updraft.boot-helper") != std::string::npos);
        REQUIRE(plist.find("AbandonProcessGroup") == std::string::npos);
        REQUIRE(HelperSetup::systemdUnit(computer.s.places).find("KillMode") == std::string::npos);
        REQUIRE(HelperSetup(computer.s).status());
        REQUIRE_MESSAGE(HelperSetup(computer.s).uninstall(&why), why);
        REQUIRE(computer.nothingLeft());
        REQUIRE(!HelperSetup(computer.s).status());
    }

    void aNoOrAFailureLeavesNothing()
    {
        Computer computer;
        computer.yes = false;

        UPDRAFT_COMPARE(computer.install(), std::string("nothing was changed"));
        REQUIRE((computer.nothingLeft() && computer.ran.empty()));
        computer.yes = true;
        computer.open.insert(computer.s.places.folder); // others could change it
        REQUIRE(computer.install().find("removed again") != std::string::npos);
        REQUIRE(computer.nothingLeft());
        computer.open.erase(computer.s.places.folder);
        computer.starts = false;
        REQUIRE(computer.install().find("launchd did not start") != std::string::npos);
        REQUIRE(computer.nothingLeft());
    }

    void aFailedRenewalKeepsTheOldOne()
    {
        Computer computer;

        UPDRAFT_COMPARE(computer.install(), std::string());

        const std::string config = *Fs::readFile(computer.s.places.config(), 10000);

        write(computer.dir.filePath("ipxe.efi"), "another loader");

        int tries = 0; // the new one never starts, the old one does

        computer.s.run = [&](const std::vector<std::string>& w)
        {
            return w[1] != "bootstrap" || ++tries > 10;
        };

        const std::string why = computer.install();

        REQUIRE_MESSAGE(why.find("from before runs again") != std::string::npos, why);
        UPDRAFT_COMPARE(*Fs::readFile(computer.s.places.config(), 10000), config);
        UPDRAFT_COMPARE(*Fs::readFile(computer.s.places.files() + "/ipxe.efi", 100), std::string("loader"));
        REQUIRE((Fs::existsAny(computer.s.places.serviceFile) && Fs::existsAny(computer.s.programs.copyPath()) &&
                 !Fs::existsAny(computer.s.places.folder + ".before")));
    }

    void whatIsNotInstalled()
    {
        const auto refused = [](const std::function<void(Computer&)>& change, const std::string& reason)
        {
            Computer computer;

            change(computer);

            const std::string why = computer.install();

            REQUIRE_MESSAGE(why.find(reason) != std::string::npos, why);
            REQUIRE((computer.nothingLeft() && computer.ran.empty()));
        };

        const auto archive = [](Computer& c)
        {
            c.r.user = "root";
        };

        refused(archive, "needs no helper");

        const auto setUnknownUser = [](Computer& c)
        {
            c.r.user = "nobody-here";
        };

        refused(setUnknownUser, "no account");

        const auto setNoDhcp = [](Computer& c)
        {
            c.r.network.set("dhcp", "none");
        };

        refused(setNoDhcp, "nothing to do as root");

        const auto setForeignAddress = [](Computer& c)
        {
            c.r.network.set("address", "10.0.0.21");
        };

        refused(setForeignAddress, "does not carry");

        const auto dropEfiPin = [](Computer& c)
        {
            c.r.iPxeEfi.clear();
        };

        refused(dropEfiPin, "ipxe must pin");

        const auto repeatPin = [](Computer& c)
        {
            c.r.iPxeArm64 = c.r.iPxeEfi;
        };

        refused(repeatPin, "rename one");

        const auto linkSelfToHomebrew = [](Computer& c)
        {
            write(c.s.self, MacProgram::program({ "/opt/homebrew/lib/libx.dylib" }));
        };

        refused(linkSelfToHomebrew, "must not run as root");

        const auto linkBrewToHomebrew = [](Computer& c)
        {
            write(c.dir.filePath("brew"), MacProgram::program({ "/opt/homebrew/lib/libx.dylib" }));
        };

        refused(linkBrewToHomebrew, "libx");
    }

    void statusNamesWhatIsOld()
    {
        Computer computer;

        UPDRAFT_COMPARE(computer.install(), std::string());
        computer.said.clear();
        write(computer.dir.filePath("brew"), MacProgram::program({ "/usr/lib/libc.dylib" }));
        write(computer.s.self, MacProgram::program({ "/usr/lib/libc.dylib" }));
        HelperSetup(computer.s).status();
        REQUIRE(computer.all().find("dnsmasq is older") != std::string::npos);
        REQUIRE(computer.all().find("another version") != std::string::npos);
        UPDRAFT_COMPARE(computer.install(), std::string()); // which renews both
        computer.said.clear();
        HelperSetup(computer.s).status();
        REQUIRE(computer.all().find("install again") == std::string::npos);
    }

    void theCopyStaysForASystemsAgent()
    {
        Computer computer;

        UPDRAFT_COMPARE(computer.install(), std::string());
        computer.s.agentIsSystems = true;

        std::string why;

        REQUIRE(HelperSetup(computer.s).uninstall(&why));
        REQUIRE(Fs::existsAny(computer.s.programs.copyPath()));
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
