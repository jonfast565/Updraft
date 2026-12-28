#include "support/Test.h"
#include "updraft/base/Version.h"
#include "updraft/base/VersionRange.h"

using updraft::base::Version;
using updraft::base::VersionRange;

class TstBaseVersion
{
public:
    void parseValid()
    {
        for (const char* s :
        {
            "1.2.3", "1.0.0-alpha.1", "1.0.0+20130313144700", "1.0.0-beta+exp.sha.5114f85", "0.0.0", "1.0.0-0.3.7",
            "1.0.0-x-y-z.--"
        })
        {
            const auto version = Version::parse(s);

            REQUIRE_MESSAGE(version, s);
            UPDRAFT_COMPARE(version->toString(), std::string(s));
        }

        UPDRAFT_COMPARE(Version::parse("v1.2.3")->toString(), std::string("1.2.3"));
        UPDRAFT_COMPARE(Version::parse("  1.2.3 \n")->toString(), std::string("1.2.3"));
    }

    void parseInvalid()
    {
        for (const char* s :
        {
            "", "1", "1.2", "01.2.3", "1.2.3-", "1.2.3-01", "1.2.3-a..b", "1.2.3+", "1.2.3+a..b", "a.b.c", "1.2.3.4",
            "99999999999.0.0", "vv1.2.3", "1.2.3-a_b", "-1.2.3", "1..3"
        })
        {
            REQUIRE_MESSAGE(!Version::parse(s), s);
        }
    }

    void precedence()
    {
        const char* ordered[] =
        {
            "1.0.0-alpha", "1.0.0-alpha.1", "1.0.0-alpha.beta", "1.0.0-beta", "1.0.0-beta.2", "1.0.0-beta.11",
            "1.0.0-rc.1", "1.0.0", "1.0.1", "1.1.0", "2.0.0", "10.0.0"
        };

        for (std::size_t i = 0; i + 1 < std::size(ordered); ++i)
        {
            const auto version = *Version::parse(ordered[i]);
            const auto parsedVersion = *Version::parse(ordered[i + 1]);

            REQUIRE_MESSAGE(version < parsedVersion, ordered[i]);
            REQUIRE((parsedVersion > version && version != parsedVersion && version <= parsedVersion &&
                     parsedVersion >= version));
        }

        UPDRAFT_COMPARE(*Version::parse("1.0.0+a"), *Version::parse("1.0.0+b"));
        REQUIRE(*Version::parse("1.0.0-9") < *Version::parse("1.0.0-10")); // numeric identifiers compare as numbers
    }

    void range()
    {
        const struct
        {
            const char* range;
            const char* version;
            bool inside;
        } rows[] =
        {
            { "", "0.0.1", true },
            { "*", "9.9.9", true },
            { ">=1.0.0", "1.0.0", true },
            { ">=1.0.0", "0.9.9", false },
            { ">=1.0.0", "1.0.0-rc.1", false },
            { ">=1.0.0 <2.0.0", "1.9.9", true },
            { ">=1.0.0, <2.0.0", "2.0.0", false },
            { "=1.4.2", "1.4.2", true },
            { "1.4.2", "1.4.3", false },
            { "<=1.0.0", "1.0.0", true },
            { ">1.0.0", "1.0.0", false }
        };

        for (const auto& r : rows)
        {
            const auto range = VersionRange::parse(r.range);

            REQUIRE_MESSAGE(range, r.range);
            REQUIRE_MESSAGE(range->contains(*Version::parse(r.version)) == r.inside, r.range);
        }

        REQUIRE(!VersionRange::parse(">=1.x"));
    }
};

UPDRAFT_CASE(TstBaseVersion, parseValid)
UPDRAFT_CASE(TstBaseVersion, parseInvalid)
UPDRAFT_CASE(TstBaseVersion, precedence)
UPDRAFT_CASE(TstBaseVersion, range)
