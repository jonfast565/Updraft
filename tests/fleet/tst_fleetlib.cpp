#include "updraft/core/Crypto.h"
#include "updraft/fleet/CommandSigner.h"
#include "updraft/fleet/Presence.h"
#include "updraft/core/QtTime.h"
#include "updraft/core/QtText.h"
#include "updraft/fleet/RuleEngine.h"

#include <QJsonDocument>
#include <QJsonObject>
#include <QtTest>

using namespace updraft;
using namespace updraft::fleet;

static const QDateTime kNow = QDateTime(QDate(2026, 12, 17), QTime(12, 0), QTimeZone::UTC);

static base::TimePoint at(const QDateTime &t) { return QtTime::toStd(t); }
static QString q(const std::string &s) { return QString::fromStdString(s); }
static QByteArray enc(const Command &c) { return QtBytes::fromStd(CommandCodec::encode(c)); }
static std::optional<Command> dec(const QByteArray &b, QString *why = nullptr)
{
    std::string w;
    auto c = CommandCodec::decode(QtBytes::view(b), &w);
    if (why) *why = q(w);
    return c;
}
static QByteArray signQ(const Command &c, const QByteArray &key) { return QtBytes::fromStd(CommandSigner::sign(c, QtBytes::view(key))); }
static VerifiedCommand verifyQ(const QByteArray &env, const QByteArray &pub, const CommandContext &ctx)
{
    return CommandVerifier::verify(QtBytes::view(env), QtBytes::view(pub), ctx);
}

static ComplianceRule rule(const QString &json)
{
    QString why;
    const auto r = RuleParser::fromJson(QJsonDocument::fromJson(json.toUtf8()).object(), &why);
    return r ? *r : ComplianceRule{};
}

static Command install(qint64 serial = 5)
{
    Command c;
    c.id = "cmd-1";
    c.serial = serial;
    c.issued = at(kNow.addSecs(-60));
    c.expires = at(kNow.addSecs(3600));
    c.action = CommandAction::Install;
    c.product = "acme";
    c.version = "2.0.0";
    c.machines = {"abcdef0123456789"};
    return c;
}

class TstFleetLib : public QObject {
    Q_OBJECT
private slots:
    void presenceUsesIntervalMultiples()
    {
        using P = Presence;
        QCOMPARE(PresenceClassifier::classify(QtTime::toStd(kNow.addSecs(-60)), QtTime::toStd(kNow), 15), P::Online);
        QCOMPARE(PresenceClassifier::classify(QtTime::toStd(kNow.addSecs(-45 * 60)), QtTime::toStd(kNow), 15), P::Stale);
        QCOMPARE(PresenceClassifier::classify(QtTime::toStd(kNow.addSecs(-150 * 60)), QtTime::toStd(kNow), 15), P::Offline);
        QCOMPARE(PresenceClassifier::classify(std::nullopt, QtTime::toStd(kNow), 15), P::NeverSeen);
        QCOMPARE(PresenceClassifier::classify(QtTime::toStd(kNow.addSecs(-60)), QtTime::toStd(kNow), 0), P::Online);   // a bad interval is treated as 1 minute
    }

    void ruleParserRejectsBadRules()
    {
        QVERIFY(RuleParser::fromJson(QJsonDocument::fromJson(R"({"id":"a","title":"t","fact":"x","op":"present"})").object()));
        const QStringList bad = {
            R"({"id":"A","title":"t","fact":"x","op":"present"})",
            R"({"id":"a","title":"","fact":"x","op":"present"})",
            R"({"id":"a","title":"t","fact":"bad fact","op":"present"})",
            R"({"id":"a","title":"t","fact":"x","op":"nope"})",
            R"({"id":"a","title":"t","fact":"x","op":"eq"})",
            R"({"id":"a","title":"t","fact":"x","op":"eq","value":[1]})",
            R"({"id":"a","title":"t","fact":"x","op":"version_ge","value":"banana"})",
            R"({"id":"a","title":"t","fact":"x","op":"present","host_group":"no spaces"})",
        };
        for (const QString &b : bad) {
            QString why;
            QVERIFY2(!RuleParser::fromJson(QJsonDocument::fromJson(b.toUtf8()).object(), &why), qPrintable(b));
            QVERIFY(!why.isEmpty());
        }
    }

    void ruleRoundTripsThroughJson()
    {
        const ComplianceRule r = rule(R"({"id":"agent-new","title":"Agent is current","fact":"agent.version","op":"version_ge","value":"1.4.0","host_group":"lab"})");
        const auto again = RuleParser::fromJson(RuleParser::toJson(r));
        QVERIFY(again);
        QCOMPARE(again->id, r.id);
        QCOMPARE(again->hostGroup, QString("lab"));
        QCOMPARE(again->op, RuleOp::VersionGe);
    }

    void versionRuleComparesSemver()
    {
        const ComplianceRule r = rule(R"({"id":"v","title":"t","fact":"agent.version","op":"version_ge","value":"1.10.0"})");
        QCOMPARE(RuleEngine::evaluate(r, {{"agent.version", "1.9.0"}}, {}).verdict, Verdict::Fail);   // not a string compare
        QCOMPARE(RuleEngine::evaluate(r, {{"agent.version", "1.10.0"}}, {}).verdict, Verdict::Pass);
        QCOMPARE(RuleEngine::evaluate(r, {{"agent.version", "garbage"}}, {}).verdict, Verdict::Fail);
    }

    void missingFactIsUnknownNotPass()
    {
        const ComplianceRule r = rule(R"({"id":"d","title":"t","fact":"disk.free_gb","op":"ge","value":5})");
        const Finding f = RuleEngine::evaluate(r, {}, {});
        QCOMPARE(f.verdict, Verdict::Unknown);
        QVERIFY(f.evidence.contains("not reported"));
    }

    void numericAndBoolComparisons()
    {
        const ComplianceRule num = rule(R"({"id":"d","title":"t","fact":"disk.free_gb","op":"ge","value":5})");
        QCOMPARE(RuleEngine::evaluate(num, {{"disk.free_gb", 12}}, {}).verdict, Verdict::Pass);
        QCOMPARE(RuleEngine::evaluate(num, {{"disk.free_gb", 4.5}}, {}).verdict, Verdict::Fail);
        QCOMPARE(RuleEngine::evaluate(num, {{"disk.free_gb", 10}}, {}).verdict, Verdict::Pass);   // 10 >= 5 numerically, not as text
        const ComplianceRule flag = rule(R"({"id":"h","title":"t","fact":"health.ok","op":"eq","value":true})");
        QCOMPARE(RuleEngine::evaluate(flag, {{"health.ok", true}}, {}).verdict, Verdict::Pass);
        QCOMPARE(RuleEngine::evaluate(flag, {{"health.ok", false}}, {}).verdict, Verdict::Fail);
    }

    void presentAndAbsent()
    {
        const ComplianceRule present = rule(R"({"id":"p","title":"t","fact":"x","op":"present"})");
        const ComplianceRule absent = rule(R"({"id":"a","title":"t","fact":"x","op":"absent"})");
        QCOMPARE(RuleEngine::evaluate(present, {}, {}).verdict, Verdict::Fail);
        QCOMPARE(RuleEngine::evaluate(present, {{"x", 1}}, {}).verdict, Verdict::Pass);
        QCOMPARE(RuleEngine::evaluate(absent, {}, {}).verdict, Verdict::Pass);
        QCOMPARE(RuleEngine::evaluate(absent, {{"x", 1}}, {}).verdict, Verdict::Fail);
    }

    void hostGroupScopeAndPassRate()
    {
        const QList<ComplianceRule> rules = {
            rule(R"({"id":"all","title":"t","fact":"x","op":"present"})"),
            rule(R"({"id":"lab","title":"t","fact":"y","op":"present","host_group":"lab"})"),
        };
        const QList<Finding> f = RuleEngine::evaluateAll(rules, {{"x", 1}}, {"office"});
        QCOMPARE(f[1].verdict, Verdict::NotApplicable);
        QCOMPARE(RuleEngine::passRate(f), 1.0);
        QCOMPARE(RuleEngine::passRate(RuleEngine::evaluateAll(rules, {}, {"lab"})), 0.0);   // unknown does not pass
        QCOMPARE(RuleEngine::passRate({}), -1.0);
    }

    void commandCodecRoundTrips()
    {
        const Command c = install();
        const auto back = dec(enc(c));
        QVERIFY(back);
        QCOMPARE(back->id, c.id);
        QCOMPARE(back->serial, c.serial);
        QCOMPARE(back->action, CommandAction::Install);
        QCOMPARE(q(back->version), QString("2.0.0"));
        QCOMPARE(back->machines, c.machines);
        QCOMPARE(back->expires, c.expires);
    }

    void aSignedCommandCarriesTheAcceptedLicence()
    {
        Command c = install();
        c.acceptLicense = "LGPL-3.0";
        const auto back = dec(enc(c));
        QVERIFY(back);
        QCOMPARE(q(back->acceptLicense), QString("LGPL-3.0"));
        const auto with = [&](const QJsonValue &v) { QJsonObject o = QJsonDocument::fromJson(enc(install())).object(); o["accept_license"] = v; return QJsonDocument(o).toJson(); };
        QVERIFY(!dec(with(QString(121, 'x'))));
        QVERIFY(!dec(with("two\nlines")));
        QVERIFY(!dec(with(5)));
        Command rb = install();
        rb.action = CommandAction::Rollback;
        QJsonObject o = QJsonDocument::fromJson(enc(rb)).object();
        o["accept_license"] = "x";
        QVERIFY(!dec(QJsonDocument(o).toJson()));
    }

    void commandCodecRejectsBadCommands()
    {
        const auto base = [] { return QJsonDocument::fromJson(enc(install())).object(); };
        const auto without = [&](const char *key) { QJsonObject o = base(); o.remove(QLatin1String(key)); return QJsonDocument(o).toJson(); };
        const auto with = [&](const char *key, const QJsonValue &v) { QJsonObject o = base(); o[QLatin1String(key)] = v; return QJsonDocument(o).toJson(); };
        for (const QByteArray &b : {QByteArray(), QByteArray("[]"), without("machines"), without("id"), with("serial", 0), with("action", "reformat"),
                                    with("version", "x"), with("v", 2), with("machines", QJsonArray{"NOT-HEX"}), with("expires", "2000-01-01T00:00:00Z"),
                                    QByteArray(CommandCodec::kMaxPayloadBytes + 1, ' ')}) {
            QString why;
            QVERIFY2(!dec(b, &why), b.left(60).constData());
            QVERIFY(!why.isEmpty());
        }
    }

    void targetingByMachineGroupAndAll()
    {
        Command c = install();
        QVERIFY(c.targets("abcdef0123456789", {}));
        QVERIFY(!c.targets("0000000011111111", {"lab"}));
        c.hostGroups = {"lab"};
        QVERIFY(c.targets("0000000011111111", {"lab"}));
        c.machines.clear();
        c.hostGroups.clear();
        c.allMachines = true;
        QVERIFY(c.targets("anyone", {}));
    }

    void signedCommandVerifies()
    {
        const auto kp = crypto::generateKeyPair();
        const QByteArray env = signQ(install(), kp.secretKey);
        QVERIFY(!env.isEmpty());
        const CommandContext ctx{"abcdef0123456789", {}, at(kNow), 4};
        const auto v = verifyQ(env, crypto::toBase64(kp.publicKey).toLatin1(), ctx);
        QVERIFY2(v.command.has_value(), v.error.c_str());
        QCOMPARE(v.command->product, QString("acme"));
    }

    void wrongKeyOrTamperedPayloadIsRefused()
    {
        const auto kp = crypto::generateKeyPair();
        const auto other = crypto::generateKeyPair();
        const QByteArray env = signQ(install(), kp.secretKey);
        const CommandContext ctx{"abcdef0123456789", {}, at(kNow), 0};
        QVERIFY(!verifyQ(env, crypto::toBase64(other.publicKey).toLatin1(), ctx).command);

        QJsonObject o = QJsonDocument::fromJson(env).object();
        QByteArray payload = QByteArray::fromBase64(o["payload"].toString().toLatin1());
        payload.replace("2.0.0", "9.9.9");
        o["payload"] = QString::fromLatin1(payload.toBase64());
        const auto bad = verifyQ(QJsonDocument(o).toJson(), crypto::toBase64(kp.publicKey).toLatin1(), ctx);
        QVERIFY(!bad.command);
        QCOMPARE(q(bad.error), QString("signature verification failed"));
    }

    void expiredReplayedFutureAndForeignCommandsAreRefused()
    {
        const auto kp = crypto::generateKeyPair();
        const QByteArray pub = crypto::toBase64(kp.publicKey).toLatin1();
        const QByteArray env = signQ(install(5), kp.secretKey);
        QCOMPARE(verifyQ(env, pub, {"abcdef0123456789", {}, at(kNow.addDays(1)), 0}).error, QString("command expired"));
        QCOMPARE(verifyQ(env, pub, {"abcdef0123456789", {}, at(kNow), 5}).error, QString("command serial already seen"));
        QCOMPARE(verifyQ(env, pub, {"abcdef0123456789", {}, at(kNow.addDays(-1)), 0}).error, QString("command issued in the future"));
        const auto foreign = verifyQ(env, pub, {"0000000011111111", {}, at(kNow), 0});
        QVERIFY(!foreign.command);
        QVERIFY(foreign.notForThisMachine);
    }

    void malformedEnvelopesAreRefusedWithoutCrashing()
    {
        const auto kp = crypto::generateKeyPair();
        const QByteArray pub = crypto::toBase64(kp.publicKey).toLatin1();
        const CommandContext ctx{"abcdef0123456789", {}, at(kNow), 0};
        for (const QByteArray &b : {QByteArray(), QByteArray("null"), QByteArray("{}"), QByteArray(R"({"payload":"!!","signature":"!!"})"),
                                    QByteArray(40000, '{')})
            QVERIFY(!verifyQ(b, pub, ctx).command);
        QVERIFY(!verifyQ(signQ(install(), kp.secretKey), "not a key", ctx).command);
    }
};

QTEST_APPLESS_MAIN(TstFleetLib)
#include "tst_fleetlib.moc"
