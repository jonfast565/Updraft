#include "updraft/core/Platform.h"
#include "updraft/core/Rollout.h"
#include "updraft/core/Version.h"

#include <QtTest>

using namespace updraft;

class TstVersion : public QObject {
    Q_OBJECT
private slots:
    void parseValid_data()
    {
        QTest::addColumn<QString>("in");
        QTest::addColumn<QString>("out");
        QTest::newRow("plain") << "1.2.3" << "1.2.3";
        QTest::newRow("v-prefix") << "v1.2.3" << "1.2.3";
        QTest::newRow("pre") << "1.0.0-alpha.1" << "1.0.0-alpha.1";
        QTest::newRow("build") << "1.0.0+20130313144700" << "1.0.0+20130313144700";
        QTest::newRow("pre+build") << "1.0.0-beta+exp.sha.5114f85" << "1.0.0-beta+exp.sha.5114f85";
    }
    void parseValid()
    {
        QFETCH(QString, in);
        QFETCH(QString, out);
        const auto v = Version::parse(in);
        QVERIFY(v);
        QCOMPARE(v->toString(), out);
    }

    void parseInvalid_data()
    {
        QTest::addColumn<QString>("in");
        for (const char *s : {"", "1", "1.2", "01.2.3", "1.2.3-", "1.2.3-01", "a.b.c", "1.2.3.4", "99999999999.0.0"})
            QTest::newRow(s) << QString::fromLatin1(s);
    }
    void parseInvalid()
    {
        QFETCH(QString, in);
        QVERIFY(!Version::parse(in));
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
            QVERIFY2(a < b, qPrintable(ordered[i] + " < " + ordered[i + 1]));
            QVERIFY(b > a);
        }
    }

    void buildMetadataIgnored()
    {
        QCOMPARE(*Version::parse("1.0.0+a"), *Version::parse("1.0.0+b"));
    }

    void range_data()
    {
        QTest::addColumn<QString>("range");
        QTest::addColumn<QString>("version");
        QTest::addColumn<bool>("inside");
        QTest::newRow("empty") << "" << "0.0.1" << true;
        QTest::newRow("star") << "*" << "9.9.9" << true;
        QTest::newRow("ge in") << ">=1.0.0" << "1.0.0" << true;
        QTest::newRow("ge out") << ">=1.0.0" << "0.9.9" << false;
        QTest::newRow("ge pre out") << ">=1.0.0" << "1.0.0-rc.1" << false;
        QTest::newRow("and in") << ">=1.0.0 <2.0.0" << "1.9.9" << true;
        QTest::newRow("and out") << ">=1.0.0, <2.0.0" << "2.0.0" << false;
        QTest::newRow("eq") << "=1.4.2" << "1.4.2" << true;
        QTest::newRow("bare eq") << "1.4.2" << "1.4.3" << false;
    }
    void range()
    {
        QFETCH(QString, range);
        QFETCH(QString, version);
        QFETCH(bool, inside);
        const auto r = VersionRange::parse(range);
        QVERIFY(r);
        QCOMPARE(r->contains(*Version::parse(version)), inside);
    }

    void rangeInvalid() { QVERIFY(!VersionRange::parse(QStringLiteral(">=1.x"))); }

    void platformId()
    {
        const QString id = currentPlatformId();
        QVERIFY(id.contains(u'-'));
        QVERIFY(!id.contains(u"unknown"));
        QCOMPARE(machineId(), machineId());
        QCOMPARE(machineId().size(), 32);
    }

    void rolloutBucketIsStableAndSpread()
    {
        QCOMPARE(rolloutBucket("m1", "app", "1.0.0"), rolloutBucket("m1", "app", "1.0.0"));
        // Fixed value (SHA-256 of "machine-a:acme-app:1.4.2", first 4 bytes BE, mod 100) guards
        // against algorithm changes that would reshuffle every fleet, and proves cross-OS determinism.
        QCOMPARE(rolloutBucket("machine-a", "acme-app", "1.4.2"), 83);

        int counts[10] = {};
        for (int i = 0; i < 5000; ++i) {
            const int b = rolloutBucket(QString::number(i), "app", "1.0.0");
            QVERIFY(b >= 0 && b < 100);
            ++counts[b / 10];
        }
        for (int c : counts)
            QVERIFY2(c > 400 && c < 600, "bucket distribution is badly skewed");
    }
};

QTEST_GUILESS_MAIN(TstVersion)
#include "tst_version.moc"
