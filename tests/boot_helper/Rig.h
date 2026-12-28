// +--------------------------------------------------------------------------------------------------+
// | File:        Rig.h                                                                               |
// | Description: A helper with everything it needs in one folder.                                    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "support/File.h"
#include "support/Perm.h"
#include "support/TempDir.h"
#include "support/TestLoop.h"
#include "support/Wait.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Json.h"
#include "updraft/base/Text.h"
#include "updraft/boot_helper/BootHelper.h"

#include <cstdint>
#include <memory>
#include <set>
#include <string>
#include <vector>
#include <unistd.h>

// A boot helper with a stand-in for dnsmasq, in one folder and without root.
namespace updraft::test
{

using namespace updraft::boot_helper;
using base::Fs;
using base::Json;
using boot_net::DnsmasqProgram;
inline const std::int64_t kUser = ::geteuid() == 0 ? 501 : std::int64_t(::geteuid()); // whom a socket can be given to

inline void write(const std::string& path, const std::string& text, int mode = 0644)
{
    REQUIRE(Fs::writeFileAtomic(path, text));
    REQUIRE(File::setPermissions(path, Perm::permissionsFromMode(mode)));
}

// A helper with everything it needs in one folder.
struct Rig
{
    TempDir dir;
    std::set<std::string> open; // what other people can change
    BootHelper::Options o;
    std::int64_t peer = kUser;
    std::vector<std::string> log;
    std::unique_ptr<BootHelper> helper;

    Rig()
    {
        o.places.folder = dir.filePath("folder");
        o.places.work = dir.filePath("work");
        o.places.socket = dir.filePath("s");

        o.places.safe = [this](const std::string& p)
        {
            return !open.contains(p);
        };

        REQUIRE(Fs::makeDirs(o.places.files()));
        write(o.places.files() + "/ipxe.efi", "loader");

        DnsmasqProgram::Places places;
        places.system = { dir.filePath("dnsmasq") };
        places.folder = dir.filePath("copy");
        places.others = {};
        places.safe = o.places.safe;

        o.programs = DnsmasqProgram(places);
        o.pause = std::chrono::milliseconds(20);
        o.settle = std::chrono::milliseconds(500);

        o.peers = [this](std::intptr_t)
        {
            ipc::Peer otherPeer;
            otherPeer.known = true;
            otherPeer.uid = peer;

            return otherPeer;
        };

        std::string why;
        const std::string config = R"({"uid":)" + std::to_string(kUser) +
                                   R"(,"user":"jon","network":{"dhcp":"proxy","interface":")" + loopback() +
                                   R"(","address":"127.0.0.1","ipxe":{"efi":{"name":"ipxe.efi","sha256":")" +
                                   base::Crypto::sha256Hex("loader") + R"("}}}})";

        REQUIRE_MESSAGE(HelperConfig::read(*Json::parse(config), &o.config, &why), why);
        dnsmasq("trap '' HUP\necho 'dnsmasq-dhcp: DHCPACK(en0) 10.0.0.7 52:54:00:aa:bb:cc web01'\nexec sleep 60");
    }

    static std::string loopback() { return Fs::existsAny("/sys/class/net/lo") ? "lo" : "lo0"; }

    void dnsmasq(const std::string& does)
    {
        write(dir.filePath("dnsmasq"),
              "#!/bin/sh\n[ \"$1\" = --test ] && exit 0\necho $$ > '" + dir.filePath("pid") + "'\n" + does + "\n",
              0755);
    }

    void start()
    {
        std::string why;

        const auto keepLine = [this](const std::string& l)
        {
            log.push_back(l);
        };

        helper = std::make_unique<BootHelper>(TestLoop::loop(), o, keepLine);
        REQUIRE_MESSAGE(helper->start(&why), why);
    }

    std::int64_t pid()
    {
        std::int64_t n = 0;

        const auto done = [&]
        {
            return base::Text::toInt64(base::Text::trimmed(Fs::readFile(dir.filePath("pid"), 100).value_or("")), &n);
        };

        REQUIRE(Wait::waitFor(done, 5000));
        return n;
    }

    std::string hosts() const { return Fs::readFile(o.places.work + "/hosts", 10000).value_or("?"); }
};

} // namespace updraft::test
