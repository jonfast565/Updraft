// boot_net: which dnsmasq root runs and the copy it is made from, what a Mac program loads, and the network's checks.
#include "MacProgram.h"
#include "support/TempDir.h"
#include "support/Test.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Sha256.h"
#include "updraft/boot_net/BootNetwork.h"
#include "updraft/boot_net/DnsmasqProgram.h"
#include "updraft/boot_net/MachO.h"

#include <set>
#include <string>

using namespace updraft;
using base::Json;
using boot_net::BootNetwork;
using boot_net::DnsmasqProgram;
using boot_net::MachO;

class TstBootNet : MacProgram
{
    static void write(const std::string& path, const std::string& bytes)
    {
        REQUIRE(base::Fs::writeFileAtomic(path, bytes));
    }

    // A computer in a folder: a system's place, the copy's, and Homebrew's, which others can change.
    struct Computer
    {
        test::TempDir dir;
        std::set<std::string> open;
        DnsmasqProgram::Places places;

        Computer()
        {
            for (const char* d : { "system", "brew" })
            {
                REQUIRE(base::Fs::makeDirs(dir.filePath(d)));
            }

            open.insert(brew());
            places.system = { system() };
            places.folder = dir.filePath("copy");
            places.others = { brew() };
            places.root = true;

            places.safe = [this](const std::string& p)
            {
                return !open.contains(p);
            };
        }

        std::string system() const { return dir.filePath("system") + "/dnsmasq"; }

        std::string brew() const { return dir.filePath("brew") + "/dnsmasq"; }

        DnsmasqProgram programs() const { return DnsmasqProgram(places); }
    };

    static Json network()
    {
        return *Json::parse(
            R"({"dhcp":"dnsmasq","interface":"en0","address":"10.0.0.20","dhcp_range":["10.0.0.100","10.0.0.150"],"ipxe":{"efi":{"name":"ipxe.efi","sha256":")" +
            std::string(64, 'a') + R"("}}})");
    }

public:
    void readsWhatAProgramLoads()
    {
        UPDRAFT_COMPARE(MachO::foreign(program({ "/usr/lib/libSystem.B.dylib", "/System/Library/Frameworks/A" })),
                        std::string());
        REQUIRE(
            MachO::foreign(program({ "/usr/lib/libSystem.B.dylib", "/opt/homebrew/lib/libx.dylib" })).find("libx") !=
            std::string::npos);

        for (const std::uint32_t kind : { 0x80000018u, 0x8000001fu, 0x20u, 0x80000023u, 0x27u })
        {
            REQUIRE(!MachO::foreign(program({ "@rpath/libx.dylib" }, kind)).empty());
        }

        REQUIRE(!MachO::foreign(program({ "/usr/lib/../../Users/x/liba.dylib" })).empty());

        // one bad architecture is enough
        UPDRAFT_COMPARE(MachO::libraries(fat({ program({ "/usr/lib/a" }), program({ "/usr/lib/b" }) }))->size(),
                        std::size_t(2));
        REQUIRE(!MachO::foreign(fat({ program({ "/usr/lib/a" }), program({ "/opt/b" }) })).empty());
    }

    void refusesWhatIsNoProgram()
    {
        const std::string good = program({ "/usr/lib/libSystem.B.dylib" });

        for (std::size_t n = 0; n < good.size() - 8; ++n)
        {
            REQUIRE(!MachO::libraries(good.substr(0, n)));
        }

        for (const std::string& bad :
        {
            std::string("#!/bin/sh\n"), number(0xfeedface, 4) + std::string(60, '\0'),
            fat({}), fat({ fat({ good }) })
        })
        {
            REQUIRE(!MachO::foreign(bad).empty());
        }
    }

    void rootTakesTheSystemsThenTheCopy()
    {
        Computer computer;

        UPDRAFT_COMPARE(computer.programs().find(""), std::string());
        write(computer.brew(), program({ "/usr/lib/libSystem.B.dylib" }));
        UPDRAFT_COMPARE(computer.programs().find(""), std::string()); // others can change it

        std::string why;
        const auto found = computer.programs().candidate("", &why);

        REQUIRE_MESSAGE(found, why);
        REQUIRE_MESSAGE(computer.programs().keep(*found, &why), why);
        UPDRAFT_COMPARE(computer.programs().find(""), computer.programs().copyPath());
        UPDRAFT_COMPARE(computer.programs().warning(""), std::string());
        write(computer.system(), "x");
        UPDRAFT_COMPARE(computer.programs().find(""), computer.system());
        computer.places.root = false; // a person's own agent may use Homebrew's
        base::Fs::remove(computer.system());
        computer.programs().forget();
        UPDRAFT_COMPARE(computer.programs().find(""), computer.brew());
    }

    void aCopyOthersCanChangeIsNotRun()
    {
        Computer computer;

        write(computer.brew(), program({ "/usr/lib/a" }));

        const auto found = computer.programs().candidate("", nullptr);

        REQUIRE(computer.programs().keep(*found, nullptr));
        computer.open.insert(computer.programs().copyPath());
        UPDRAFT_COMPARE(computer.programs().find(""), std::string());
        computer.open.insert(computer.places.folder);

        std::string why;

        REQUIRE(!computer.programs().keep(*found, &why));
        REQUIRE(why.find("no administrators") != std::string::npos);
    }

    void anOldCopyIsReportedNotRenewed()
    {
        Computer computer;
        const std::string before = program({ "/usr/lib/a" });

        write(computer.brew(), before);
        REQUIRE(computer.programs().copy() == DnsmasqProgram::Copy::None);

        const auto found = computer.programs().candidate("", nullptr);

        write(computer.brew(), program({ "/usr/lib/b" })); // changed after the yes: what was shown is what is kept
        REQUIRE(computer.programs().keep(*found, nullptr));
        UPDRAFT_COMPARE(*base::Fs::readFile(computer.programs().copyPath(), 4096), before);
        REQUIRE(computer.programs().copy() == DnsmasqProgram::Copy::Older);
        REQUIRE(computer.programs().warning("").find("older") != std::string::npos);
        write(computer.brew(), before);
        REQUIRE(computer.programs().copy() == DnsmasqProgram::Copy::Fresh);
        base::Fs::remove(computer.brew());
        REQUIRE(computer.programs().copy() == DnsmasqProgram::Copy::SourceGone);
    }

    void whatCannotBeCopied()
    {
        Computer computer;
        std::string why;

        REQUIRE(!computer.programs().candidate("", &why));
        REQUIRE(why.find("brew install") != std::string::npos);
        write(computer.brew(), program({ "/opt/homebrew/lib/libx.dylib" }));
        REQUIRE(!computer.programs().candidate("", &why));
        REQUIRE(why.find("libx") != std::string::npos);
        REQUIRE(!computer.programs().candidate(computer.dir.filePath("brew"), &why)); // a folder
    }

    void aNamedOneRunsWithAWarning()
    {
        Computer computer;

        write(computer.brew(), "x");
        UPDRAFT_COMPARE(computer.programs().find(computer.brew()), computer.brew());
        REQUIRE(computer.programs().warning(computer.brew()).find("can change it") != std::string::npos);
        UPDRAFT_COMPARE(computer.programs().find("/nowhere/dnsmasq"), std::string());
    }

    void aNetworkIsReadAndWrittenTheSame()
    {
        BootNetwork bootNetwork;
        BootNetwork again;
        std::string why;

        REQUIRE_MESSAGE(BootNetwork::read(network(), "", &bootNetwork, &why), why);
        REQUIRE_MESSAGE(BootNetwork::read(bootNetwork.toJson(), "", &again, &why), why);
        REQUIRE(bootNetwork == again);
        UPDRAFT_COMPARE(bootNetwork.baseUrl(), std::string("http://10.0.0.20:8069"));

        Json bad = network();

        bad.set("address", "10.0.0.120");
        REQUIRE(!BootNetwork::read(bad, "netboot.", &bootNetwork, &why));
        UPDRAFT_COMPARE(why, std::string("netboot.dhcp_range must not include netboot.address"));
    }
};

UPDRAFT_CASE(TstBootNet, readsWhatAProgramLoads)
UPDRAFT_CASE(TstBootNet, refusesWhatIsNoProgram)
UPDRAFT_CASE(TstBootNet, rootTakesTheSystemsThenTheCopy)
UPDRAFT_CASE(TstBootNet, aCopyOthersCanChangeIsNotRun)
UPDRAFT_CASE(TstBootNet, anOldCopyIsReportedNotRenewed)
UPDRAFT_CASE(TstBootNet, whatCannotBeCopied)
UPDRAFT_CASE(TstBootNet, aNamedOneRunsWithAWarning)
UPDRAFT_CASE(TstBootNet, aNetworkIsReadAndWrittenTheSame)
