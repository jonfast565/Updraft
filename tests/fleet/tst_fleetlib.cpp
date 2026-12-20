#include "updraft/core/Crypto.h"
#include "updraft/core/QtJson.h"
#include "updraft/fleet/CommandSigner.h"
#include "updraft/fleet/Presence.h"
#include "updraft/core/QtTime.h"
#include "updraft/core/QtText.h"
#include "updraft/fleet/RuleEngine.h"

#include <QJsonDocument>
#include <QJsonObject>
#include "Test.h"
#include <QtCore>

using namespace updraft;
using namespace updraft::fleet;

// Qt-side helpers for the std rule API.
[[maybe_unused]] static updraft::base::Json F(const QVariantMap &m) { return updraft::QtJson::fromQt(QJsonObject::fromVariantMap(m)); }
[[maybe_unused]] static std::optional<updraft::fleet::ComplianceRule> fromQ(const QJsonObject &o, QString *why = nullptr)
{
    std::string w;
    auto r = updraft::fleet::RuleParser::fromJson(updraft::QtJson::fromQt(o), &w);
    if (why) *why = QString::fromStdString(w);
    return r;
}
[[maybe_unused]] static QJsonObject toQ(const updraft::fleet::ComplianceRule &r) { return updraft::QtJson::toQt(updraft::fleet::RuleParser::toJson(r)).toObject(); }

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
    const auto r = fromQ(QJsonDocument::fromJson(json.toUtf8()).object());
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
public:
    void presenceUsesIntervalMultiples()
    {
        using P = Presence;
        UPDRAFT_COMPARE(PresenceClassifier::classify(QtTime::toStd(kNow.addSecs(-60)), QtTime::toStd(kNow), 15), P::Online);
        UPDRAFT_COMPARE(PresenceClassifier::classify(QtTime::toStd(kNow.addSecs(-45 * 60)), QtTime::toStd(kNow), 15), P::Stale);
        UPDRAFT_COMPARE(PresenceClassifier::classify(QtTime::toStd(kNow.addSecs(-150 * 60)), QtTime::toStd(kNow), 15), P::Offline);
        UPDRAFT_COMPARE(PresenceClassifier::classify(std::nullopt, QtTime::toStd(kNow), 15), P::NeverSeen);
        UPDRAFT_COMPARE(PresenceClassifier::classify(QtTime::toStd(kNow.addSecs(-60)), QtTime::toStd(kNow), 0), P::Online);   // a bad interval is treated as 1 minute
    }

    void ruleParserRejectsBadRules()
    {
        REQUIRE(fromQ(QJsonDocument::fromJson(R"({"id":"a","title":"t","fact":"x","op":"present"})").object()));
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
            REQUIRE_MESSAGE(!fromQ(QJsonDocument::fromJson(b.toUtf8()).object(), &why), qPrintable(b));
            REQUIRE(!why.isEmpty());
        }
    }

    void ruleRoundTripsThroughJson()
    {
        const ComplianceRule r = rule(R"({"id":"agent-new","title":"Agent is current","fact":"agent.version","op":"version_ge","value":"1.4.0","host_group":"lab"})");
        const auto again = fromQ(toQ(r));
        REQUIRE(again);
        UPDRAFT_COMPARE(again->id, r.id);
        UPDRAFT_COMPARE(again->hostGroup, std::string("lab"));
        UPDRAFT_COMPARE(again->op, RuleOp::VersionGe);
    }

    void versionRuleComparesSemver()
    {
        const ComplianceRule r = rule(R"({"id":"v","title":"t","fact":"agent.version","op":"version_ge","value":"1.10.0"})");
        UPDRAFT_COMPARE(RuleEngine::evaluate(r, F({{"agent.version", "1.9.0"}}), {}).verdict, Verdict::Fail);   // not a string compare
        UPDRAFT_COMPARE(RuleEngine::evaluate(r, F({{"agent.version", "1.10.0"}}), {}).verdict, Verdict::Pass);
        UPDRAFT_COMPARE(RuleEngine::evaluate(r, F({{"agent.version", "garbage"}}), {}).verdict, Verdict::Fail);
    }

    void missingFactIsUnknownNotPass()
    {
        const ComplianceRule r = rule(R"({"id":"d","title":"t","fact":"disk.free_gb","op":"ge","value":5})");
        const Finding f = RuleEngine::evaluate(r, F({}), {});
        UPDRAFT_COMPARE(f.verdict, Verdict::Unknown);
        REQUIRE(q(f.evidence).contains("not reported"));
    }

    void numericAndBoolComparisons()
    {
        const ComplianceRule num = rule(R"({"id":"d","title":"t","fact":"disk.free_gb","op":"ge","value":5})");
        UPDRAFT_COMPARE(RuleEngine::evaluate(num, F({{"disk.free_gb", 12}}), {}).verdict, Verdict::Pass);
        UPDRAFT_COMPARE(RuleEngine::evaluate(num, F({{"disk.free_gb", 4.5}}), {}).verdict, Verdict::Fail);
        UPDRAFT_COMPARE(RuleEngine::evaluate(num, F({{"disk.free_gb", 10}}), {}).verdict, Verdict::Pass);   // 10 >= 5 numerically, not as text
        const ComplianceRule flag = rule(R"({"id":"h","title":"t","fact":"health.ok","op":"eq","value":true})");
        UPDRAFT_COMPARE(RuleEngine::evaluate(flag, F({{"health.ok", true}}), {}).verdict, Verdict::Pass);
        UPDRAFT_COMPARE(RuleEngine::evaluate(flag, F({{"health.ok", false}}), {}).verdict, Verdict::Fail);
    }

    void presentAndAbsent()
    {
        const ComplianceRule present = rule(R"({"id":"p","title":"t","fact":"x","op":"present"})");
        const ComplianceRule absent = rule(R"({"id":"a","title":"t","fact":"x","op":"absent"})");
        UPDRAFT_COMPARE(RuleEngine::evaluate(present, F({}), {}).verdict, Verdict::Fail);
        UPDRAFT_COMPARE(RuleEngine::evaluate(present, F({{"x", 1}}), {}).verdict, Verdict::Pass);
        UPDRAFT_COMPARE(RuleEngine::evaluate(absent, F({}), {}).verdict, Verdict::Pass);
        UPDRAFT_COMPARE(RuleEngine::evaluate(absent, F({{"x", 1}}), {}).verdict, Verdict::Fail);
    }

    void hostGroupScopeAndPassRate()
    {
        const std::vector<ComplianceRule> rules = {
            rule(R"({"id":"all","title":"t","fact":"x","op":"present"})"),
            rule(R"({"id":"lab","title":"t","fact":"y","op":"present","host_group":"lab"})"),
        };
        const std::vector<Finding> f = RuleEngine::evaluateAll(rules, F({{"x", 1}}), {"office"});
        UPDRAFT_COMPARE(f[1].verdict, Verdict::NotApplicable);
        UPDRAFT_COMPARE(RuleEngine::passRate(f), 1.0);
        UPDRAFT_COMPARE(RuleEngine::passRate(RuleEngine::evaluateAll(rules, F({}), {"lab"})), 0.0);   // unknown does not pass
        UPDRAFT_COMPARE(RuleEngine::passRate({}), -1.0);
    }

    void commandCodecRoundTrips()
    {
        const Command c = install();
        const auto back = dec(enc(c));
        REQUIRE(back);
        UPDRAFT_COMPARE(back->id, c.id);
        UPDRAFT_COMPARE(back->serial, c.serial);
        UPDRAFT_COMPARE(back->action, CommandAction::Install);
        UPDRAFT_COMPARE(q(back->version), QString("2.0.0"));
        UPDRAFT_COMPARE(back->machines, c.machines);
        UPDRAFT_COMPARE(back->expires, c.expires);
    }

    void aSignedCommandCarriesTheAcceptedLicence()
    {
        Command c = install();
        c.acceptLicense = "LGPL-3.0";
        const auto back = dec(enc(c));
        REQUIRE(back);
        UPDRAFT_COMPARE(q(back->acceptLicense), QString("LGPL-3.0"));
        const auto with = [&](const QJsonValue &v) { QJsonObject o = QJsonDocument::fromJson(enc(install())).object(); o["accept_license"] = v; return QJsonDocument(o).toJson(); };
        REQUIRE(!dec(with(QString(121, 'x'))));
        REQUIRE(!dec(with("two\nlines")));
        REQUIRE(!dec(with(5)));
        Command rb = install();
        rb.action = CommandAction::Rollback;
        QJsonObject o = QJsonDocument::fromJson(enc(rb)).object();
        o["accept_license"] = "x";
        REQUIRE(!dec(QJsonDocument(o).toJson()));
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
            REQUIRE_MESSAGE(!dec(b, &why), b.left(60).constData());
            REQUIRE(!why.isEmpty());
        }
    }

    void targetingByMachineGroupAndAll()
    {
        Command c = install();
        REQUIRE(c.targets("abcdef0123456789", {}));
        REQUIRE(!c.targets("0000000011111111", {"lab"}));
        c.hostGroups = {"lab"};
        REQUIRE(c.targets("0000000011111111", {"lab"}));
        c.machines.clear();
        c.hostGroups.clear();
        c.allMachines = true;
        REQUIRE(c.targets("anyone", {}));
    }

    void signedCommandVerifies()
    {
        const auto kp = crypto::generateKeyPair();
        const QByteArray env = signQ(install(), kp.secretKey);
        REQUIRE(!env.isEmpty());
        const CommandContext ctx{"abcdef0123456789", {}, at(kNow), 4};
        const auto v = verifyQ(env, crypto::toBase64(kp.publicKey).toLatin1(), ctx);
        REQUIRE_MESSAGE(v.command.has_value(), v.error.c_str());
        UPDRAFT_COMPARE(v.command->product, QString("acme"));
    }

    void wrongKeyOrTamperedPayloadIsRefused()
    {
        const auto kp = crypto::generateKeyPair();
        const auto other = crypto::generateKeyPair();
        const QByteArray env = signQ(install(), kp.secretKey);
        const CommandContext ctx{"abcdef0123456789", {}, at(kNow), 0};
        REQUIRE(!verifyQ(env, crypto::toBase64(other.publicKey).toLatin1(), ctx).command);

        QJsonObject o = QJsonDocument::fromJson(env).object();
        QByteArray payload = QByteArray::fromBase64(o["payload"].toString().toLatin1());
        payload.replace("2.0.0", "9.9.9");
        o["payload"] = QString::fromLatin1(payload.toBase64());
        const auto bad = verifyQ(QJsonDocument(o).toJson(), crypto::toBase64(kp.publicKey).toLatin1(), ctx);
        REQUIRE(!bad.command);
        UPDRAFT_COMPARE(q(bad.error), QString("signature verification failed"));
    }

    void expiredReplayedFutureAndForeignCommandsAreRefused()
    {
        const auto kp = crypto::generateKeyPair();
        const QByteArray pub = crypto::toBase64(kp.publicKey).toLatin1();
        const QByteArray env = signQ(install(5), kp.secretKey);
        UPDRAFT_COMPARE(verifyQ(env, pub, {"abcdef0123456789", {}, at(kNow.addDays(1)), 0}).error, QString("command expired"));
        UPDRAFT_COMPARE(verifyQ(env, pub, {"abcdef0123456789", {}, at(kNow), 5}).error, QString("command serial already seen"));
        UPDRAFT_COMPARE(verifyQ(env, pub, {"abcdef0123456789", {}, at(kNow.addDays(-1)), 0}).error, QString("command issued in the future"));
        const auto foreign = verifyQ(env, pub, {"0000000011111111", {}, at(kNow), 0});
        REQUIRE(!foreign.command);
        REQUIRE(foreign.notForThisMachine);
    }

    void malformedEnvelopesAreRefusedWithoutCrashing()
    {
        const auto kp = crypto::generateKeyPair();
        const QByteArray pub = crypto::toBase64(kp.publicKey).toLatin1();
        const CommandContext ctx{"abcdef0123456789", {}, at(kNow), 0};
        for (const QByteArray &b : {QByteArray(), QByteArray("null"), QByteArray("{}"), QByteArray(R"({"payload":"!!","signature":"!!"})"),
                                    QByteArray(40000, '{')})
            REQUIRE(!verifyQ(b, pub, ctx).command);
        REQUIRE(!verifyQ(signQ(install(), kp.secretKey), "not a key", ctx).command);
    }
};

UPDRAFT_CASE(TstFleetLib, presenceUsesIntervalMultiples)
UPDRAFT_CASE(TstFleetLib, ruleParserRejectsBadRules)
UPDRAFT_CASE(TstFleetLib, ruleRoundTripsThroughJson)
UPDRAFT_CASE(TstFleetLib, versionRuleComparesSemver)
UPDRAFT_CASE(TstFleetLib, missingFactIsUnknownNotPass)
UPDRAFT_CASE(TstFleetLib, numericAndBoolComparisons)
UPDRAFT_CASE(TstFleetLib, presentAndAbsent)
UPDRAFT_CASE(TstFleetLib, hostGroupScopeAndPassRate)
UPDRAFT_CASE(TstFleetLib, commandCodecRoundTrips)
UPDRAFT_CASE(TstFleetLib, aSignedCommandCarriesTheAcceptedLicence)
UPDRAFT_CASE(TstFleetLib, commandCodecRejectsBadCommands)
UPDRAFT_CASE(TstFleetLib, targetingByMachineGroupAndAll)
UPDRAFT_CASE(TstFleetLib, signedCommandVerifies)
UPDRAFT_CASE(TstFleetLib, wrongKeyOrTamperedPayloadIsRefused)
UPDRAFT_CASE(TstFleetLib, expiredReplayedFutureAndForeignCommandsAreRefused)
UPDRAFT_CASE(TstFleetLib, malformedEnvelopesAreRefusedWithoutCrashing)
