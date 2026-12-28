#include "support/Rows.h"
#include "support/Test.h"
#include "updraft/base/Platform.h"
#include "updraft/base/Text.h"
#include "updraft/base/Version.h"
#include "updraft/base/VersionRange.h"

#include <iterator>
#include <string>
#include <vector>

using namespace updraft;

class TstVersion
{
public:
    void parseValid_data()
    {
        ::updraft::test::Rows::column("in");
        ::updraft::test::Rows::column("out");
        ::updraft::test::Rows::newRow("plain")
            << static_cast<std::string>("1.2.3") << static_cast<std::string>("1.2.3");
        ::updraft::test::Rows::newRow("v-prefix")
            << static_cast<std::string>("v1.2.3") << static_cast<std::string>("1.2.3");
        ::updraft::test::Rows::newRow("pre")
            << static_cast<std::string>("1.0.0-alpha.1") << static_cast<std::string>("1.0.0-alpha.1");
        ::updraft::test::Rows::newRow("build")
            << static_cast<std::string>("1.0.0+20130313144700") << static_cast<std::string>("1.0.0+20130313144700");
        ::updraft::test::Rows::newRow("pre+build") << static_cast<std::string>("1.0.0-beta+exp.sha.5114f85")
                                                   << static_cast<std::string>("1.0.0-beta+exp.sha.5114f85");
    }

    void parseValid()
    {
        UPDRAFT_FETCH(std::string, in);
        UPDRAFT_FETCH(std::string, out);

        const auto version = ::updraft::base::Version::parse(in);

        REQUIRE(version);
        UPDRAFT_COMPARE(version->toString(), out);
    }

    void parseInvalid_data()
    {
        ::updraft::test::Rows::column("in");

        for (const char* s : { "", "1", "1.2", "01.2.3", "1.2.3-", "1.2.3-01", "a.b.c", "1.2.3.4", "99999999999.0.0" })
        {
            ::updraft::test::Rows::newRow(s) << static_cast<std::string>(std::string(s));
        }
    }

    void parseInvalid()
    {
        UPDRAFT_FETCH(std::string, in);
        REQUIRE(!::updraft::base::Version::parse(in));
    }

    void precedence()
    {
        // Ordering from semver.org section 11.
        const std::vector<std::string> ordered =
        {
            "1.0.0-alpha", "1.0.0-alpha.1", "1.0.0-alpha.beta", "1.0.0-beta", "1.0.0-beta.2", "1.0.0-beta.11",
            "1.0.0-rc.1", "1.0.0", "1.0.1", "1.1.0", "2.0.0", "10.0.0"
        };

        for (int i = 0; i + 1 < std::ssize(ordered); ++i)
        {
            const auto version = *::updraft::base::Version::parse(ordered[i]);
            const auto parsedVersion = *::updraft::base::Version::parse(ordered[i + 1]);

            REQUIRE_MESSAGE(version < parsedVersion, (ordered[i] + " < " + ordered[i + 1]).c_str());
            REQUIRE(parsedVersion > version);
        }
    }

    void buildMetadataIgnored()
    {
        UPDRAFT_COMPARE(*::updraft::base::Version::parse("1.0.0+a"), *::updraft::base::Version::parse("1.0.0+b"));
    }

    void range_data()
    {
        ::updraft::test::Rows::column("range");
        ::updraft::test::Rows::column("version");
        ::updraft::test::Rows::column("inside");
        ::updraft::test::Rows::newRow("empty")
            << static_cast<std::string>("") << static_cast<std::string>("0.0.1") << static_cast<bool>(true);
        ::updraft::test::Rows::newRow("star")
            << static_cast<std::string>("*") << static_cast<std::string>("9.9.9") << static_cast<bool>(true);
        ::updraft::test::Rows::newRow("ge in")
            << static_cast<std::string>(">=1.0.0") << static_cast<std::string>("1.0.0") << static_cast<bool>(true);
        ::updraft::test::Rows::newRow("ge out")
            << static_cast<std::string>(">=1.0.0") << static_cast<std::string>("0.9.9") << static_cast<bool>(false);
        ::updraft::test::Rows::newRow("ge pre out")
            << static_cast<std::string>(">=1.0.0") << static_cast<std::string>("1.0.0-rc.1")
            << static_cast<bool>(false);
        ::updraft::test::Rows::newRow("and in") << static_cast<std::string>(">=1.0.0 <2.0.0")
                                                << static_cast<std::string>("1.9.9") << static_cast<bool>(true);
        ::updraft::test::Rows::newRow("and out") << static_cast<std::string>(">=1.0.0, <2.0.0")
                                                 << static_cast<std::string>("2.0.0") << static_cast<bool>(false);
        ::updraft::test::Rows::newRow("eq")
            << static_cast<std::string>("=1.4.2") << static_cast<std::string>("1.4.2") << static_cast<bool>(true);
        ::updraft::test::Rows::newRow("bare eq")
            << static_cast<std::string>("1.4.2") << static_cast<std::string>("1.4.3") << static_cast<bool>(false);
    }

    void range()
    {
        UPDRAFT_FETCH(std::string, range);
        UPDRAFT_FETCH(std::string, version);
        UPDRAFT_FETCH(bool, inside);

        const auto parsedRange = ::updraft::base::VersionRange::parse(range);

        REQUIRE(parsedRange);
        UPDRAFT_COMPARE(parsedRange->contains(*::updraft::base::Version::parse(version)), inside);
    }

    void rangeInvalid() { REQUIRE(!::updraft::base::VersionRange::parse(std::string(">=1.x"))); }

    void platformId()
    {
        const std::string id = ::updraft::base::Platform::currentPlatformId();

        REQUIRE((id.find('-') != std::string::npos));
        REQUIRE(!::updraft::base::Text::contains(id, "unknown"));
        UPDRAFT_COMPARE(::updraft::base::Platform::machineId(), ::updraft::base::Platform::machineId());
        UPDRAFT_COMPARE(::updraft::base::Platform::machineId().size(), 32);
    }
};

UPDRAFT_DATA_CASE(TstVersion, parseValid)
UPDRAFT_DATA_CASE(TstVersion, parseInvalid)
UPDRAFT_CASE(TstVersion, precedence)
UPDRAFT_CASE(TstVersion, buildMetadataIgnored)
UPDRAFT_DATA_CASE(TstVersion, range)
UPDRAFT_CASE(TstVersion, rangeInvalid)
UPDRAFT_CASE(TstVersion, platformId)
