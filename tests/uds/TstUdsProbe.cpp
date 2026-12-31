// SystemProbe against the Qt calls it replaces in Prerequisites (QVersionNumber, QRegularExpression,
// QOperatingSystemVersion, QStorageInfo).
#include "support/Test.h"
#include "updraft/base/Fs.h"
#include "updraft/base/ScratchDir.h"
#include "updraft/uds/SystemProbe.h"

#include <map>
#include <string>

using updraft::uds::SystemProbe;

class TstUdsProbe
{
public:
    void versionsAreComparedByTheirNumbers()
    {
        for (const auto& [text, want] : std::map<std::string, std::string>
        {
            { "14.38.33130.00", "14.38.33130.0" },
            { "1.2abc", "1.2" },
            { "", "" },
            { "abc", "" },
            { "1..2", "1" },
            { "v1.2", "" },
            { "007.1", "7.1" },
            { "1.", "1" },
            { "1.2-rc.3", "1.2" },
            { " 1. 2", "1.2" },
            { "+3.+4", "3.4" },
            { "1.4294967296", "1" }
        })
        {
            UPDRAFT_COMPARE(SystemProbe::format(SystemProbe::segments(text)), want);
        }

        REQUIRE((SystemProbe::atLeast("1.2.0", "1.2") && !SystemProbe::atLeast("1.2", "1.2.0")));
        REQUIRE((SystemProbe::atLeast("1.10", "1.9") && !SystemProbe::atLeast("1.9", "1.10")));
        REQUIRE((SystemProbe::atLeast("1.2", "1.2") && SystemProbe::atLeast("2", "")));
        REQUIRE((SystemProbe::atLeast("", "") && !SystemProbe::atLeast("", "1")));
        UPDRAFT_COMPARE(SystemProbe::firstVersion("Python 3.11.2 (main)"), std::string("3.11.2"));
        UPDRAFT_COMPARE(SystemProbe::firstVersion("openjdk 21 2023-09-19 build 21.0.1+12"), std::string("21.0.1"));
        UPDRAFT_COMPARE(SystemProbe::firstVersion("release 9"), std::string());
        UPDRAFT_COMPARE(SystemProbe::firstVersion("none"), std::string());
    }

    void theNewestRuntime()
    {
        const std::string listing =
            "Microsoft.NETCore.App 6.0.36 [/usr/share]\nMicrosoft.NETCore.App 8.0.9 [/usr/share]\n"
            "Microsoft.NETCore.App 8.0.11 [/usr/share]\nMicrosoft.AspNetCore.App 9.0.0 [/usr/share]\n"
            "Microsoft.NETCore.App\nnonsense\n";

        const auto newest = [&](const char* family, int major)
        {
            return SystemProbe::newestRuntime(listing, family, major);
        };

        UPDRAFT_COMPARE(newest("Microsoft.NETCore.App", -1), std::string("8.0.11"));
        UPDRAFT_COMPARE(newest("Microsoft.NETCore.App", 6), std::string("6.0.36"));
        UPDRAFT_COMPARE(newest("Microsoft.NETCore.App", 7), std::string());
        UPDRAFT_COMPARE(newest("Microsoft.WindowsDesktop.App", -1), std::string());
    }

    void whatProgramsSay()
    {
        REQUIRE(!SystemProbe::osVersion().empty());
        REQUIRE(!SystemProbe::segments(SystemProbe::osVersion()).empty());

#ifndef _WIN32
        // some print their version to stderr
        REQUIRE(SystemProbe::commandOutput("/bin/sh -c \"echo Python 3.11.2 >&2\"").find("3.11.2") !=
                std::string::npos);
#endif
        REQUIRE(SystemProbe::commandOutput("no-such-program-updraft --version").empty());
        REQUIRE(SystemProbe::commandOutput("").empty());
    }
};

UPDRAFT_CASE(TstUdsProbe, versionsAreComparedByTheirNumbers)
UPDRAFT_CASE(TstUdsProbe, theNewestRuntime)
UPDRAFT_CASE(TstUdsProbe, whatProgramsSay)
