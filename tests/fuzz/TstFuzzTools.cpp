#include "FuzzSupport.h"
#include "support/Test.h"
#include "updraft/agent_work/PackageRunner.h"
#include "updraft/os_packages/Apt.h"
#include "updraft/os_packages/Dnf.h"
#include "updraft/os_packages/PackageManagers.h"
#include "updraft/os_packages/Pkgman.h"
#include "updraft/rule_lang/Packages.h"
#include "updraft/uds/PackagedFiles.h"

#include <string>
#include <vector>

using namespace updraft;
using namespace updraft::agent;
using namespace updraft::os_packages;
using uds::PackagedFiles;

// What the package managers' tools print is read by hand: whatever it is, reading it must neither crash nor name a
// package that isn't one.
class TstFuzzTools
{
    static constexpr int kRounds = 4000;

    static void valid(const std::set<std::string>& names)
    {
        for (const std::string& name : names)
        {
            REQUIRE(fleet::Packages::validName(name));
        }
    }

public:
    void removals()
    {
        test::Random rng(41);
        const std::string apt = "0 upgraded, 0 newly installed, 2 to remove and 0 not upgraded.\n"
                                "Remv curl [8.14.1-2]\nRemv libcurl4t64:i386 [8.14.1-2]\n";
        const std::string rpm = "error: Failed dependencies:\n"
                                "\tlibcurl >= 7.52.0 is needed by (installed) librepo-1.21.2-2.fc45.aarch64\n";
        const std::string pkgman = "The following changes will be made:\n  in system:\n"
                                   "    uninstall package jq-1.8.1-1\n    uninstall package oniguruma-6.9.8-1\n"
                                   "Continue? [yes/no] (yes) : ";
        for (int i = 0; i < kRounds; ++i)
        {
            const std::string h = mutate(rng, pkgman);
            const std::string a = mutate(rng, apt);
            const std::string r = mutate(rng, rpm);

            valid(Pkgman().goesAlong(h, h, { "jq" }).value_or(std::set<std::string>()));
            valid(Apt().goesAlong(a, a, { "curl" }).value_or(std::set<std::string>()));
            valid(Dnf().goesAlong(r, r, { "libcurl" }).value_or(std::set<std::string>()));
        }
    }

    void holds()
    {
        test::Random rng(42);

        const std::vector<std::pair<std::string, std::string>> samples
        {
            {
                "apt",
                "curl\nhtop\n"
            },
            {
                "dnf",
                "# Added by 'versionlock add'\nPackage name: curl\nevr = 8.21.0-8.fc45\n"
            },
            {
                "dnf",
                "curl-minimal-0:7.76.1-43.el9.*\n!bash-0:5.1-1.*\n"
            },
            {
                "zypper",
                "# | Name | Type | Repository\n--+---+---\n1 | curl | package | (any)\n"
            }
        };

        for (int i = 0; i < kRounds; ++i)
        {
            for (const auto& [manager, text] : samples)
            {
                valid(PackageManagers::named(manager)->heldFrom(mutate(rng, text)).value_or(std::set<std::string>()));
            }

            valid(PackageRunner::readPins(mutate(rng, R"(["curl","htop"])")));
        }
    }

    void owners()
    {
        test::Random rng(43);
        const std::string dpkg = "diversion by dash from: /bin/sh\ndash: /bin/sh\nlibc6:arm64, libc6:i386: /usr/lib\n";
        const std::string rpm = "file /opt/x is not owned by any package\npackage coreutils\n"
                                "error: file /nope: No such file or directory\n";
        for (int i = 0; i < kRounds; ++i)
        {
            const auto found = PackagedFiles::readDpkg(mutate(rng, dpkg));
            for (const auto& [path, package] : found.value_or(std::map<std::string, std::string>()))
            {
                REQUIRE(path.starts_with("/"));
            }

            const auto owner = PackagedFiles::readRpm(mutate(rng, rpm));

            REQUIRE(owner.value_or("").find('\n') == std::string::npos);
            PackagedFiles::readConffiles(mutate(rng, " /etc/a b 0123\n /etc/old 0123 obsolete\n"));
            PackagedFiles::readRpmConfig(mutate(rng, "cn|/etc/a\n|/usr/c\n"));
        }
    }
};

UPDRAFT_CASE(TstFuzzTools, removals)
UPDRAFT_CASE(TstFuzzTools, holds)
UPDRAFT_CASE(TstFuzzTools, owners)
