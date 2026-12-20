#include "updraft/core/Platform.h"
#include "updraft/core/Version.h"

#include "Test.h"
#include <QtCore>

using namespace updraft;

class TstVersion : public QObject {
public:
    void parseValid_data()
    {
        ::updraft::test::Rows::column("in");
        ::updraft::test::Rows::column("out");
        ::updraft::test::Rows::newRow("plain") << static_cast<QString>("1.2.3") << static_cast<QString>("1.2.3");
        ::updraft::test::Rows::newRow("v-prefix") << static_cast<QString>("v1.2.3") << static_cast<QString>("1.2.3");
        ::updraft::test::Rows::newRow("pre") << static_cast<QString>("1.0.0-alpha.1") << static_cast<QString>("1.0.0-alpha.1");
        ::updraft::test::Rows::newRow("build") << static_cast<QString>("1.0.0+20130313144700") << static_cast<QString>("1.0.0+20130313144700");
        ::updraft::test::Rows::newRow("pre+build") << static_cast<QString>("1.0.0-beta+exp.sha.5114f85") << static_cast<QString>("1.0.0-beta+exp.sha.5114f85");
    }
    void parseValid()
    {
        UPDRAFT_FETCH(QString, in);
        UPDRAFT_FETCH(QString, out);
        const auto v = Version::parse(in);
        REQUIRE(v);
        UPDRAFT_COMPARE(v->toString(), out);
    }

    void parseInvalid_data()
    {
        ::updraft::test::Rows::column("in");
        for (const char *s : {"", "1", "1.2", "01.2.3", "1.2.3-", "1.2.3-01", "a.b.c", "1.2.3.4", "99999999999.0.0"})
            ::updraft::test::Rows::newRow(s) << static_cast<QString>(QString::fromLatin1(s));
    }
    void parseInvalid()
    {
        UPDRAFT_FETCH(QString, in);
        REQUIRE(!Version::parse(in));
    }

    void precedence()
    {
        // Ordering from semver.org section 11.
        const QStringList ordered = {"1.0.0-alpha", "1.0.0-alpha.1", "1.0.0-alpha.beta", "1.0.0-beta",
                                     "1.0.0-beta.2", "1.0.0-beta.11", "1.0.0-rc.1", "1.0.0",
                                     "1.0.1", "1.1.0", "2.0.0", "10.0.0"};
        for (int i = 0; i + 1 < ordered.size(); ++i) {
            const auto a = *Version::parse(ordered[i]);
            const auto b = *Version::parse(ordered[i + 1]);
            REQUIRE_MESSAGE(a < b, qPrintable(ordered[i] + " < " + ordered[i + 1]));
            REQUIRE(b > a);
        }
    }

    void buildMetadataIgnored()
    {
        UPDRAFT_COMPARE(*Version::parse("1.0.0+a"), *Version::parse("1.0.0+b"));
    }

    void range_data()
    {
        ::updraft::test::Rows::column("range");
        ::updraft::test::Rows::column("version");
        ::updraft::test::Rows::column("inside");
        ::updraft::test::Rows::newRow("empty") << static_cast<QString>("") << static_cast<QString>("0.0.1") << static_cast<bool>(true);
        ::updraft::test::Rows::newRow("star") << static_cast<QString>("*") << static_cast<QString>("9.9.9") << static_cast<bool>(true);
        ::updraft::test::Rows::newRow("ge in") << static_cast<QString>(">=1.0.0") << static_cast<QString>("1.0.0") << static_cast<bool>(true);
        ::updraft::test::Rows::newRow("ge out") << static_cast<QString>(">=1.0.0") << static_cast<QString>("0.9.9") << static_cast<bool>(false);
        ::updraft::test::Rows::newRow("ge pre out") << static_cast<QString>(">=1.0.0") << static_cast<QString>("1.0.0-rc.1") << static_cast<bool>(false);
        ::updraft::test::Rows::newRow("and in") << static_cast<QString>(">=1.0.0 <2.0.0") << static_cast<QString>("1.9.9") << static_cast<bool>(true);
        ::updraft::test::Rows::newRow("and out") << static_cast<QString>(">=1.0.0, <2.0.0") << static_cast<QString>("2.0.0") << static_cast<bool>(false);
        ::updraft::test::Rows::newRow("eq") << static_cast<QString>("=1.4.2") << static_cast<QString>("1.4.2") << static_cast<bool>(true);
        ::updraft::test::Rows::newRow("bare eq") << static_cast<QString>("1.4.2") << static_cast<QString>("1.4.3") << static_cast<bool>(false);
    }
    void range()
    {
        UPDRAFT_FETCH(QString, range);
        UPDRAFT_FETCH(QString, version);
        UPDRAFT_FETCH(bool, inside);
        const auto r = VersionRange::parse(range);
        REQUIRE(r);
        UPDRAFT_COMPARE(r->contains(*Version::parse(version)), inside);
    }

    void rangeInvalid() { REQUIRE(!VersionRange::parse(QStringLiteral(">=1.x"))); }

    void platformId()
    {
        const QString id = currentPlatformId();
        REQUIRE(id.contains(u'-'));
        REQUIRE(!id.contains(u"unknown"));
        UPDRAFT_COMPARE(machineId(), machineId());
        UPDRAFT_COMPARE(machineId().size(), 32);
    }

};

UPDRAFT_DATA_CASE(TstVersion, parseValid)
UPDRAFT_DATA_CASE(TstVersion, parseInvalid)
UPDRAFT_CASE(TstVersion, precedence)
UPDRAFT_CASE(TstVersion, buildMetadataIgnored)
UPDRAFT_DATA_CASE(TstVersion, range)
UPDRAFT_CASE(TstVersion, rangeInvalid)
UPDRAFT_CASE(TstVersion, platformId)
