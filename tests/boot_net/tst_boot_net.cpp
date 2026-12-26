// boot_net: which dnsmasq root runs and the copy it is made from, what a Mac program loads, and the network's checks.
#include "Files.h"
#include "Test.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/Fs.h"
#include "updraft/boot_net/BootNetwork.h"
#include "updraft/boot_net/DnsmasqProgram.h"
#include "updraft/boot_net/MachO.h"

#include <set>
#include <string>
#include <vector>

using namespace updraft;
using base::Json;
using boot_net::BootNetwork;
using boot_net::DnsmasqProgram;
using boot_net::MachO;

class TstBootNet {
    static std::string number(std::uint64_t v, int size, bool big = false)
    {
        std::string s;
        for (int i = 0; i < size; ++i) s += char((v >> (8 * (big ? size - 1 - i : i))) & 0xff);
        return s;
    }
    // A Mac program that is nothing but its header and the libraries it loads.
    static std::string program(const std::vector<std::string> &libraries, std::uint32_t kind = 0xc)
    {
        std::string commands;
        for (std::string name : libraries) {
            name.resize((name.size() + 8) / 8 * 8, '\0');
            commands += number(kind, 4) + number(24 + name.size(), 4) + number(24, 4) + std::string(12, '\0') + name;
        }
        return number(0xfeedfacf, 4) + number(0x0100000c, 4) + number(0, 4) + number(2, 4) + number(libraries.size(), 4) + number(commands.size(), 4) + number(0, 8) + commands;
    }
    static std::string fat(const std::vector<std::string> &programs)
    {
        std::string head = number(0xcafebabe, 4, true) + number(programs.size(), 4, true), body;
        const std::size_t start = 8 + 20 * programs.size();
        for (const std::string &p : programs) {
            head += number(0, 8) + number(start + body.size(), 4, true) + number(p.size(), 4, true) + number(0, 4);
            body += p;
        }
        return head + body;
    }
    static void write(const std::string &path, const std::string &bytes) { REQUIRE(base::Fs::writeFileAtomic(path, bytes)); }

    // A computer in a folder: a system's place, the copy's, and Homebrew's, which others can change.
    struct Computer {
        test::TempDir dir;
        std::set<std::string> open;
        DnsmasqProgram::Places places;
        Computer()
        {
            for (const char *d : {"system", "brew"}) REQUIRE(base::Fs::makeDirs(dir.filePath(d)));
            open.insert(brew());
            places.system = {system()};
            places.folder = dir.filePath("copy");
            places.others = {brew()};
            places.root = true;
            places.safe = [this](const std::string &p) { return !open.contains(p); };
        }
        std::string system() const { return dir.filePath("system") + "/dnsmasq"; }
        std::string brew() const { return dir.filePath("brew") + "/dnsmasq"; }
        DnsmasqProgram programs() const { return DnsmasqProgram(places); }
    };
    static Json network()
    {
        return *Json::parse(R"({"dhcp":"dnsmasq","interface":"en0","address":"10.0.0.20","dhcp_range":["10.0.0.100","10.0.0.150"],"ipxe":{"efi":{"name":"ipxe.efi","sha256":")" + std::string(64, 'a') + R"("}}})");
    }

public:
    void readsWhatAProgramLoads()
    {
        UPDRAFT_COMPARE(MachO::foreign(program({"/usr/lib/libSystem.B.dylib", "/System/Library/Frameworks/A"})), std::string());
        REQUIRE(MachO::foreign(program({"/usr/lib/libSystem.B.dylib", "/opt/homebrew/lib/libx.dylib"})).find("libx") != std::string::npos);
        for (const std::uint32_t kind : {0x80000018u, 0x8000001fu, 0x20u, 0x80000023u, 0x27u}) REQUIRE(!MachO::foreign(program({"@rpath/libx.dylib"}, kind)).empty());
        REQUIRE(!MachO::foreign(program({"/usr/lib/../../Users/x/liba.dylib"})).empty());
        // one bad architecture is enough
        UPDRAFT_COMPARE(MachO::libraries(fat({program({"/usr/lib/a"}), program({"/usr/lib/b"})}))->size(), std::size_t(2));
        REQUIRE(!MachO::foreign(fat({program({"/usr/lib/a"}), program({"/opt/b"})})).empty());
    }
    void refusesWhatIsNoProgram()
    {
        const std::string good = program({"/usr/lib/libSystem.B.dylib"});
        for (std::size_t n = 0; n < good.size() - 8; ++n) REQUIRE(!MachO::libraries(good.substr(0, n)));
        for (const std::string &bad : {std::string("#!/bin/sh\n"), number(0xfeedface, 4) + std::string(60, '\0'), fat({}), fat({fat({good})})}) REQUIRE(!MachO::foreign(bad).empty());
    }
    void rootTakesTheSystemsThenTheCopy()
    {
        Computer c;
        UPDRAFT_COMPARE(c.programs().find(""), std::string());
        write(c.brew(), program({"/usr/lib/libSystem.B.dylib"}));
        UPDRAFT_COMPARE(c.programs().find(""), std::string());   // others can change it
        std::string why;
        const auto found = c.programs().candidate("", &why);
        REQUIRE_MESSAGE(found, why);
        REQUIRE_MESSAGE(c.programs().keep(*found, &why), why);
        UPDRAFT_COMPARE(c.programs().find(""), c.programs().copyPath());
        UPDRAFT_COMPARE(c.programs().warning(""), std::string());
        write(c.system(), "x");
        UPDRAFT_COMPARE(c.programs().find(""), c.system());
        c.places.root = false;   // a person's own agent may use Homebrew's
        base::Fs::remove(c.system());
        c.programs().forget();
        UPDRAFT_COMPARE(c.programs().find(""), c.brew());
    }
    void aCopyOthersCanChangeIsNotRun()
    {
        Computer c;
        write(c.brew(), program({"/usr/lib/a"}));
        const auto found = c.programs().candidate("", nullptr);
        REQUIRE(c.programs().keep(*found, nullptr));
        c.open.insert(c.programs().copyPath());
        UPDRAFT_COMPARE(c.programs().find(""), std::string());
        c.open.insert(c.places.folder);
        std::string why;
        REQUIRE(!c.programs().keep(*found, &why));
        REQUIRE(why.find("no administrators") != std::string::npos);
    }
    void anOldCopyIsReportedNotRenewed()
    {
        Computer c;
        const std::string before = program({"/usr/lib/a"});
        write(c.brew(), before);
        REQUIRE(c.programs().copy() == DnsmasqProgram::Copy::None);
        const auto found = c.programs().candidate("", nullptr);
        write(c.brew(), program({"/usr/lib/b"}));   // changed after the yes: what was shown is what is kept
        REQUIRE(c.programs().keep(*found, nullptr));
        UPDRAFT_COMPARE(*base::Fs::readFile(c.programs().copyPath(), 4096), before);
        REQUIRE(c.programs().copy() == DnsmasqProgram::Copy::Older);
        REQUIRE(c.programs().warning("").find("older") != std::string::npos);
        write(c.brew(), before);
        REQUIRE(c.programs().copy() == DnsmasqProgram::Copy::Fresh);
        base::Fs::remove(c.brew());
        REQUIRE(c.programs().copy() == DnsmasqProgram::Copy::SourceGone);
    }
    void whatCannotBeCopied()
    {
        Computer c;
        std::string why;
        REQUIRE(!c.programs().candidate("", &why));
        REQUIRE(why.find("brew install") != std::string::npos);
        write(c.brew(), program({"/opt/homebrew/lib/libx.dylib"}));
        REQUIRE(!c.programs().candidate("", &why));
        REQUIRE(why.find("libx") != std::string::npos);
        REQUIRE(!c.programs().candidate(c.dir.filePath("brew"), &why));   // a folder
    }
    void aNamedOneRunsWithAWarning()
    {
        Computer c;
        write(c.brew(), "x");
        UPDRAFT_COMPARE(c.programs().find(c.brew()), c.brew());
        REQUIRE(c.programs().warning(c.brew()).find("can change it") != std::string::npos);
        UPDRAFT_COMPARE(c.programs().find("/nowhere/dnsmasq"), std::string());
    }
    void aNetworkIsReadAndWrittenTheSame()
    {
        BootNetwork n, again;
        std::string why;
        REQUIRE_MESSAGE(BootNetwork::read(network(), "", &n, &why), why);
        REQUIRE_MESSAGE(BootNetwork::read(n.toJson(), "", &again, &why), why);
        REQUIRE(n == again);
        UPDRAFT_COMPARE(n.baseUrl(), std::string("http://10.0.0.20:8069"));
        Json bad = network();
        bad.set("address", "10.0.0.120");
        REQUIRE(!BootNetwork::read(bad, "netboot.", &n, &why));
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
