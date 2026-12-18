#include "updraft/model/Policy.h"
#include "updraft/model/Rollout.h"
#include "updraft/core/QtJson.h"
#include "updraft/core/QtTime.h"
#include "updraft/base/Time.h"

#include <QJsonArray>
#include <QTimeZone>
#include <QtTest>

using namespace updraft;
using Action = Resolution::Action;
Q_DECLARE_METATYPE(updraft::ResolveContext)

// Policy parsing with the Qt types these tests are written in.
static std::optional<Policy> P(const QByteArray &json, QString *why = nullptr)
{
    std::string w;
    auto p = Policy::fromJson(std::string_view(json.constData(), size_t(json.size())), &w);
    if (why) *why = QString::fromStdString(w);
    return p;
}
static std::string S(const QString &s) { return s.toStdString(); }
static base::Version V(const char *v) { return *base::Version::parse(v); }

static const QByteArray kPolicy = R"({
  "serial": 42,
  "products": {
    "acme-app": {
      "channels": {
        "stable": {"version": "1.4.2", "rollout_pct": 100, "previous": "1.4.1"},
        "beta":   {"version": "1.5.0-beta.3"},
        "staged": {"version": "1.4.2", "rollout_pct": 0, "previous": "1.4.1"},
        "bad":    {"version": "1.4.0"},
        "staged-noprev": {"version": "1.4.2", "rollout_pct": 0}
      },
      "recalled": ["1.4.0"],
      "pins": {"host-group:lab": "1.3.9", "machine:m-pinned": "1.2.0"},
      "platform_overrides": {"macos-arm64": {"stable": "1.4.1"}}
    }
  }
})";

static Policy policy()
{
    QString err;
    auto p = P(kPolicy, &err);
    if (!p)
        qFatal("%s", qPrintable(err));
    return *p;
}

static ResolveContext ctx(const QString &installed = {}, const QString &channel = "stable",
                          const QString &platform = "linux-x64", const QString &machine = "m1",
                          const QStringList &groups = {})
{
    ResolveContext c;
    c.product = "acme-app";
    c.channel = S(channel);
    c.platform = S(platform);
    c.machineId = S(machine);
    for (const QString &g : groups) c.hostGroups.push_back(S(g));
    if (!installed.isEmpty())
        c.installed = base::Version::parse(S(installed));
    return c;
}

class TstPolicy : public QObject {
    Q_OBJECT
private slots:
    void parse()
    {
        const Policy p = policy();
        QCOMPARE(p.serial, std::int64_t(42));
        const auto &pp = p.products.at("acme-app");
        QCOMPARE(pp.channels.size(), size_t(5));
        QVERIFY(pp.isRecalled(V("1.4.0")));
        QCOMPARE(pp.channels.begin()->second.forceAfterHours, -1);   // not set: never forced
        const auto forced = P(R"({"serial":1,"products":{"a":{"channels":{"s":{"version":"1.0.0","force_after_hours":48}}}}})");
        QVERIFY(forced);
        QCOMPARE(forced->products.at("a").channels.at("s").forceAfterHours, 48);
    }

    void scheduleKeysParseAndTheFormatGateRefusesNewerPolicies()
    {
        const auto p = P(R"({"serial":1,"format":2,"products":{"a":{"channels":{"s":{"version":"2.0.0","install_at":"2026-12-20T02:00:00Z","predownload":true,"next":"2.1.0"}},"schedules":{"host-group:lab":{"days":["sat"],"at":"03:00"}}}}})");
        QVERIFY(p);
        const ChannelTarget &t = p->products.at("a").channels.at("s");
        QCOMPARE(*t.installAt, *base::Time::parseIso("2026-12-20T02:00:00Z"));
        QVERIFY(t.predownload);
        QCOMPARE(t.next->toString(), std::string("2.1.0"));
        QVERIFY(p->products.at("a").schedules.at("host-group:lab").slot.enabled);
        // a policy written for a newer agent is refused, not half-understood
        QString why;
        QVERIFY(!P(R"({"serial":1,"format":3,"products":{}})", &why));
        QVERIFY2(why.contains("newer version"), qPrintable(why));
        QVERIFY(P(R"({"serial":1,"products":{}})")->format == 1);   // no key = format 1
        QVERIFY(!P(R"({"serial":1,"products":{"a":{"channels":{"s":{"version":"2.0.0","install_at":"tomorrow"}}}}})"));
        QVERIFY(!P(R"({"serial":1,"products":{"a":{"channels":{"s":{"version":"2.0.0","next":"x"}}}}})"));
        QVERIFY(!P(R"({"serial":1,"products":{"a":{"schedules":{"lab":{"at":"03:00"}}}}})"));   // must be host-group:<name>
        QVERIFY(!P(R"({"serial":1,"products":{"a":{"schedules":{"host-group:lab":{"at":"3am"}}}}})"));
    }

    // one schedule type for the publisher and the admin
    void installScheduleAllowsAndFindsTheNextMoment()
    {
        using updraft::base::TimePoint;
        const auto S = [](const QDateTime &t) { return QtTime::toStd(t); };
        const auto J = [](const QJsonObject &o) { return QtJson::fromQt(o); };
        auto at = [&](int d, int h, int m) { return S(QDateTime(QDate(2026, 12, d), QTime(h, m), QTimeZone::UTC)); };
        auto local = [&](int d, int h, int m) { return S(QDateTime(QDate(2026, 12, d), QTime(h, m))); };
        std::string why;
        // absolute: not before; local time without an offset, a real instant with one
        const auto abs = InstallSchedule::fromJson(J(QJsonObject{{"install_at", "2026-12-20T02:00:00Z"}}), &why);
        QVERIFY2(abs, why.c_str());
        QVERIFY(!abs->allows(at(19, 23, 59)));
        QVERIFY(abs->allows(at(20, 2, 0)));
        QCOMPARE(abs->nextAllowed(at(19, 12, 0)), at(20, 2, 0));
        QCOMPARE(abs->nextAllowed(at(21, 12, 0)), at(21, 12, 0));
        QCOMPARE(*InstallSchedule::parseTime("2026-12-20T02:00"), local(20, 2, 0));   // no seconds, no offset: local time
        QCOMPARE(*InstallSchedule::parseTime("2026-12-20 02:00:30+01:00"), at(20, 1, 0) + std::chrono::seconds(30));
        QVERIFY(!InstallSchedule::parseTime("20 December"));
        // weekly slot: Saturday 03:00 for 90 minutes (2026-12-19 is a Saturday)
        const auto slot = InstallSchedule::fromJson(J(QJsonObject{{"days", QJsonArray{"sat"}}, {"at", "03:00"}, {"duration_minutes", 90}}), &why);
        QVERIFY2(slot, why.c_str());
        QVERIFY(slot->slot.enabled);
        QVERIFY(slot->allows(local(19, 3, 30)));
        QVERIFY(!slot->allows(local(19, 4, 30)));
        QCOMPARE(slot->nextAllowed(local(19, 4, 30)), local(26, 3, 0));
        QCOMPARE(slot->nextAllowed(local(14, 9, 0)), local(19, 3, 0));
        // both given: both must hold
        const auto both = InstallSchedule::fromJson(J(QJsonObject{{"install_at", "2026-12-26T00:00"}, {"days", QJsonArray{"sat"}}, {"at", "03:00"}}), &why);
        QCOMPARE(both->nextAllowed(local(14, 9, 0)), local(26, 3, 0));
        QVERIFY(!InstallSchedule::fromJson(J(QJsonObject{}), &why));
        QVERIFY(!InstallSchedule::fromJson(J(QJsonObject{{"at", "03:00"}, {"duration_minutes", 0}}), &why));
        QVERIFY(!InstallSchedule::fromJson(J(QJsonObject{{"install_at", "soon"}}), &why));
        QVERIFY(!InstallSchedule::fromJson(J(QJsonObject{{"days", QJsonArray{"someday"}}, {"at", "03:00"}}), &why));
        QVERIFY2(why.find("schedule") != std::string::npos && why.find("maintenance_window") == std::string::npos, why.c_str());
    }

    void parseRejects_data()
    {
        QTest::addColumn<QByteArray>("json");
        QTest::newRow("no serial") << QByteArray(R"({"products":{}})");
        QTest::newRow("bad version") << QByteArray(R"({"serial":1,"products":{"a":{"channels":{"s":{"version":"x"}}}}})");
        QTest::newRow("bad force_after_hours") << QByteArray(R"({"serial":1,"products":{"a":{"channels":{"s":{"version":"1.0.0","force_after_hours":-5}}}}})");
        QTest::newRow("bad pct") << QByteArray(R"({"serial":1,"products":{"a":{"channels":{"s":{"version":"1.0.0","rollout_pct":101}}}}})");
    }
    void parseRejects()
    {
        QFETCH(QByteArray, json);
        QVERIFY(!P(json));
    }

    void resolveTable_data()
    {
        QTest::addColumn<ResolveContext>("c");
        QTest::addColumn<int>("action");
        QTest::addColumn<QString>("target");

        QTest::newRow("fresh install") << ctx() << int(Action::Install) << "1.4.2";
        QTest::newRow("upgrade") << ctx("1.3.0") << int(Action::Upgrade) << "1.4.2";
        QTest::newRow("up to date") << ctx("1.4.2") << int(Action::None) << "1.4.2";
        QTest::newRow("central recall to older") << ctx("1.5.0") << int(Action::Downgrade) << "1.4.2";
        QTest::newRow("beta channel") << ctx("1.4.2", "beta") << int(Action::Upgrade) << "1.5.0-beta.3";
        QTest::newRow("platform override") << ctx("1.4.2", "stable", "macos-arm64") << int(Action::Downgrade) << "1.4.1";
        QTest::newRow("group pin beats channel") << ctx("1.4.2", "stable", "linux-x64", "m1", {"lab"})
                                                 << int(Action::Downgrade) << "1.3.9";
        QTest::newRow("machine pin beats group") << ctx("1.4.2", "stable", "linux-x64", "m-pinned", {"lab"})
                                                 << int(Action::Downgrade) << "1.2.0";
        QTest::newRow("outside rollout stays") << ctx("1.4.1", "staged") << int(Action::None) << "";
        QTest::newRow("outside rollout fresh -> previous") << ctx({}, "staged") << int(Action::Install) << "1.4.1";
        QTest::newRow("running recalled, outside rollout -> previous") << ctx("1.4.0", "staged")
                                                                       << int(Action::Upgrade) << "1.4.1";
        QTest::newRow("recalled, outside rollout, no previous -> channel") << ctx("1.4.0", "staged-noprev")
                                                                           << int(Action::Upgrade) << "1.4.2";
        QTest::newRow("behind previous, outside rollout -> previous") << ctx("1.0.0", "staged")
                                                                      << int(Action::Upgrade) << "1.4.1";
        QTest::newRow("recall matches despite build metadata") << ctx("1.4.0+ci.7", "staged")
                                                               << int(Action::Upgrade) << "1.4.1";
        QTest::newRow("channel targets recalled, no previous") << ctx("1.3.0", "bad") << int(Action::Blocked) << "";
        QTest::newRow("unknown channel") << ctx("1.3.0", "nope") << int(Action::None) << "";
    }
    void resolveTable()
    {
        QFETCH(ResolveContext, c);
        QFETCH(int, action);
        QFETCH(QString, target);
        const Resolution r = policy().resolve(c);
        QVERIFY2(int(r.action) == action, qPrintable(QString("action %1, reason: %2").arg(int(r.action)).arg(QString::fromStdString(r.reason))));
        QCOMPARE(QString::fromStdString(r.target ? r.target->toString() : std::string()), target);
    }

    void rolloutBucketIsStableAndSpread()
    {
        QCOMPARE(Rollout::bucket("m1", "app", "1.0.0"), Rollout::bucket("m1", "app", "1.0.0"));
        // Fixed value (SHA-256 of "machine-a:acme-app:1.4.2", first 4 bytes BE, mod 100) guards
        // against algorithm changes that would reshuffle every fleet, and proves cross-OS determinism.
        QCOMPARE(Rollout::bucket("machine-a", "acme-app", "1.4.2"), 83);

        int counts[10] = {};
        for (int i = 0; i < 5000; ++i) {
            const int b = Rollout::bucket(std::to_string(i), "app", "1.0.0");
            QVERIFY(b >= 0 && b < 100);
            ++counts[b / 10];
        }
        for (int c : counts)
            QVERIFY2(c > 400 && c < 600, "bucket distribution is badly skewed");
    }

    void stagedRolloutRespectsBucket()
    {
        // 30% rollout: exactly the machines with bucket < 30 get the new version.
        const QByteArray json = R"({"serial":1,"products":{"p":{"channels":{"stable":
            {"version":"2.0.0","rollout_pct":30,"previous":"1.0.0"}}}}})";
        const Policy p = *P(json);
        int upgraded = 0;
        for (int i = 0; i < 1000; ++i) {
            ResolveContext c;
            c.product = "p";
            c.machineId = std::to_string(i);
            c.installed = V("1.0.0");
            const auto r = p.resolve(c);
            const bool inBucket = Rollout::bucket(c.machineId, "p", "2.0.0") < 30;
            QCOMPARE(r.action == Action::Upgrade, inBucket);
            upgraded += inBucket;
        }
        QVERIFY(upgraded > 230 && upgraded < 370);
    }

    void loweredChannelRecallsWholeFleet()
    {
        // Recall by lowering the channel while a partial rollout_pct is still set:
        // every machine above the channel version must come down, regardless of bucket.
        const QByteArray json = R"({"serial":2,"products":{"p":{"channels":{"stable":
            {"version":"1.4.2","rollout_pct":25,"previous":"1.4.1"}}}}})";
        const Policy p = *P(json);
        for (int i = 0; i < 1000; ++i) {
            ResolveContext c;
            c.product = "p";
            c.machineId = std::to_string(i);
            c.installed = V("1.5.0");
            const auto r = p.resolve(c);
            QCOMPARE(int(r.action), int(Action::Downgrade));
            QCOMPARE(r.target->toString(), std::string("1.4.2"));
        }
    }
};

QTEST_GUILESS_MAIN(TstPolicy)
#include "tst_policy.moc"
