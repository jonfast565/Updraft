// Fleet reports: agents report each job to updraft-fleet-server (queued while it is unreachable), admins read the
// summary with updraftctl fleet status, and policy promote/rollout warn when the newest version fails too often.
#include "AgentFixture.h"
#include "updraft/base/Time.h"
#include "updraft/core/QtText.h"
#include "CommandQueue.h"
#include "FleetSummary.h"
#include "MachineStore.h"
#include "ReportStore.h"
#include "updraft/core/QtJson.h"
#include "updraft/core/QtTime.h"
#include "updraft/core/Version.h"
#include "updraft/db/QtDb.h"

#include <QHash>
#include <QMap>
#include "FleetServer.h"
#include "../support/FleetServerTest.h"
#include "updraft/fleet/CommandSigner.h"
#include "updraft/agent/ReportFacts.h"
#include "updraft/agent/HoldRule.h"
#include "updraft/agent/InstallGate.h"
#include "updraft/agent/PolicyTarget.h"

#include <QCryptographicHash>
#include <QDeadlineTimer>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QProcess>

using namespace updraft;
using namespace updraft::agent;
using namespace agenttest;
static std::string engineErr;   // what the engine said last (its calls take std strings)

namespace {

const QByteArray kGoodReport = R"({"machine":"0123456789abcdef0123456789abcdef","platform":"macos-arm64","agent":"0.1.0","product":"acme-app","from":"","version":"1.0.0","channel":"stable","kind":"install","automatic":true,"outcome":"succeeded","rollback":false,"ts":"2026-12-17T10:00:00Z"})";
const QByteArray kBadMachine = R"({"machine":"/Users/someone","product":"acme-app","version":"1.0.0","outcome":"succeeded"})";
const QByteArray kBadOutcome = R"({"machine":"0123456789abcdef","product":"acme-app","version":"1.0.0","outcome":"exploded"})";

struct Http {
    int status = 0;
    QJsonObject body;
};

Http request(const QByteArray &method, const QUrl &url, const QByteArray &token, const QByteArray &body = {})
{
    QNetworkAccessManager nam;
    QNetworkRequest r(url);
    r.setHeader(QNetworkRequest::ContentTypeHeader, QByteArray("application/json"));
    if (!token.isEmpty()) r.setRawHeader("Authorization", "Bearer " + token);
    QNetworkReply *rep = method == "POST" ? nam.post(r, body) : nam.get(r);
    QEventLoop loop;
    QObject::connect(rep, &QNetworkReply::finished, &loop, &QEventLoop::quit);
    loop.exec();
    rep->deleteLater();
    return {rep->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt(), QJsonDocument::fromJson(rep->readAll()).object()};
}

FleetServer::Options serverOptions(std::uint16_t port = 0)
{
    FleetServer::Options o;
    o.http.port = port;
    o.http.maxRequest = 256 * 1024;
    o.reportToken = "agents";
    o.adminToken = "admin";
    o.keepBodies = true;
    return o;
}

QJsonObject productSummary(const QJsonObject &s, const QString &name = "acme-app")
{
    for (const QJsonValue &v : s.value("products").toArray())
        if (v.toObject().value("product").toString() == name) return v.toObject();
    return {};
}

// runs updraftctl while this process keeps serving (the server lives in-process)
std::pair<int, QString> ctl(const QStringList &args)
{
    QProcess p;
    p.start(UPDRAFTCTL_EXE, args);
    if (!p.waitForStarted(5000)) return {-1, {}};
    QDeadlineTimer limit(60000);
    while (p.state() != QProcess::NotRunning && !limit.hasExpired()) QTest::qWait(20);
    return {p.exitCode(), QString::fromUtf8(p.readAllStandardOutput() + p.readAllStandardError())};
}

// A command for the fixture's one machine (its hashed id, as the agent computes it)
QString machineHashOf(const AgentConfig &cfg)
{
    return QString::fromLatin1(QCryptographicHash::hash(QByteArray::fromStdString(cfg.publicKey + '|' + cfg.machineId), QCryptographicHash::Sha256).toHex().left(32));
}

updraft::fleet::Command installCommand(qint64 serial, const QString &version, const QString &machine, const QString &id = {})
{
    updraft::fleet::Command c;
    c.id = (id.isEmpty() ? QStringLiteral("cmd-%1").arg(serial) : id).toStdString();
    c.serial = serial;
    c.issued = updraft::base::Time::now() - std::chrono::seconds(30);
    c.expires = c.issued + std::chrono::hours(1);
    c.action = updraft::fleet::CommandAction::Install;
    c.product = "acme-app";
    c.version = version.toStdString();
    c.overrideWindow = true;
    c.machines = {machine.toStdString()};
    return c;
}

QByteArray signQ(const updraft::fleet::Command &c, const QByteArray &key)
{
    return updraft::QtBytes::fromStd(updraft::fleet::CommandSigner::sign(c, updraft::QtBytes::view(key)));
}

using updraft::QtDb;

// The Qt server's summary, kept as the reference for FleetSummary. Per product: what each machine runs now (its last successful install), how the newest version is doing, which
// errors happen where, and which machines have gone quiet.
QJsonObject qtSummary(updraft::db::Database &db, const QString &productFilter, const QString &channelFilter, int staleDays, const QDateTime &now)
{
    struct Machine { QString version, channel, lastSeen; };
    struct Product {
        QMap<QString, Machine> machines;
        QMap<QString, int> outcomes;
        QMap<QPair<QString, QString>, int> failures;   // (version, error_code) -> count
        int rollbacks = 0;
        QHash<QString, QPair<int, int>> attempts;       // version -> (attempts, failed)
    };
    QMap<QString, Product> products;
    const updraft::db::Params filter = productFilter.isEmpty() ? updraft::db::Params{} : updraft::db::Params{QtDb::text(productFilter)};
    const auto reportRows = db.query(productFilter.isEmpty()
                  ? "SELECT product, machine, version, from_version, channel, outcome, error_code, rollback, kind, received FROM reports ORDER BY id"
                  : "SELECT product, machine, version, from_version, channel, outcome, error_code, rollback, kind, received FROM reports WHERE product = ? ORDER BY id", filter);
    for (const updraft::db::Row &q : reportRows.value_or(updraft::db::Rows{})) {
        Product &p = products[QtDb::str(q, 0)];
        Machine &m = p.machines[QtDb::str(q, 1)];
        const QString version = QtDb::str(q, 2), outcome = QtDb::str(q, 5), kind = QtDb::str(q, 8);
        if (m.version.isEmpty()) m.version = QtDb::str(q, 3);   // what it had before its first report
        if (outcome == u"succeeded") m.version = version;
        if (!QtDb::str(q, 4).isEmpty()) m.channel = QtDb::str(q, 4);
        m.lastSeen = QtDb::str(q, 9);
        p.outcomes[outcome]++;
        const bool failed = outcome == u"failed" || outcome == u"rolledback";
        if (failed) p.failures[{version, QtDb::str(q, 6)}]++;
        if (q.integer(7)) p.rollbacks++;
        if (kind != u"rollback" && outcome != u"awaiting-approval") {
            auto &a = p.attempts[version];
            a.first++;
            if (failed) a.second++;
        }
    }
    // The snapshots: what a machine has right now is more current than the last install it reported
    struct Ready { QString version, reason, at; QString machine; };
    QMap<QString, QList<Ready>> readyByProduct;
    {
        const auto stateRows = db.query(productFilter.isEmpty() ? "SELECT product, machine, installed, channel, ready, ready_reason, install_at, received FROM machine_state"
                                                                   : "SELECT product, machine, installed, channel, ready, ready_reason, install_at, received FROM machine_state WHERE product = ?", filter);
        for (const updraft::db::Row &sq : stateRows.value_or(updraft::db::Rows{})) {
            Product &p = products[QtDb::str(sq, 0)];
            Machine &m = p.machines[QtDb::str(sq, 1)];
            if (!QtDb::str(sq, 2).isEmpty()) m.version = QtDb::str(sq, 2);
            if (!QtDb::str(sq, 3).isEmpty()) m.channel = QtDb::str(sq, 3);
            if (m.lastSeen.isEmpty() || QtDb::str(sq, 7) > m.lastSeen) m.lastSeen = QtDb::str(sq, 7);
            if (!QtDb::str(sq, 4).isEmpty())
                readyByProduct[QtDb::str(sq, 0)] << Ready{QtDb::str(sq, 4), QtDb::str(sq, 5), QtDb::str(sq, 6), QtDb::str(sq, 1)};
        }
    }
    const QDateTime staleBefore = now.addDays(-staleDays);
    QJsonArray out;
    for (auto it = products.cbegin(); it != products.cend(); ++it) {
        const Product &p = it.value();
        QMap<QString, int> versions;
        QJsonArray stale;
        int count = 0;
        for (auto m = p.machines.cbegin(); m != p.machines.cend(); ++m) {
            if (!channelFilter.isEmpty() && m->channel != channelFilter) continue;
            ++count;
            versions[m->version.isEmpty() ? QStringLiteral("(none)") : m->version]++;
            if (QDateTime::fromString(m->lastSeen, Qt::ISODate) < staleBefore)
                stale.append(QJsonObject{{"machine", m.key()}, {"version", m->version}, {"last_seen", m->lastSeen}});
        }
        if (count == 0) continue;
        QJsonArray va;
        for (auto v = versions.cbegin(); v != versions.cend(); ++v) va.append(QJsonObject{{"version", v.key()}, {"machines", v.value()}});
        QJsonArray fa;
        for (auto f = p.failures.cbegin(); f != p.failures.cend(); ++f)
            fa.append(QJsonObject{{"version", f.key().first}, {"error_code", f.key().second.isEmpty() ? QStringLiteral("unknown") : f.key().second}, {"count", f.value()}});
        QJsonObject outcomes;
        for (auto o = p.outcomes.cbegin(); o != p.outcomes.cend(); ++o) outcomes[o.key()] = o.value();
        QJsonObject product{{"product", it.key()}, {"machines", count}, {"versions", va}, {"outcomes", outcomes}, {"failures", fa},
                            {"rollbacks", p.rollbacks}, {"stale", stale}};
        // downloaded and waiting, by version and why; and when they will install
        QMap<QPair<QString, QString>, int> ready;
        QMap<QString, int> scheduled;
        for (const Ready &r : readyByProduct.value(it.key())) {
            if (!channelFilter.isEmpty() && p.machines.value(r.machine).channel != channelFilter) continue;
            ready[{r.version, r.reason}]++;
            if (!r.at.isEmpty() && (r.reason == u"scheduled" || r.reason == u"window")) scheduled[r.at]++;
        }
        if (!ready.isEmpty()) {
            QJsonArray ra;
            for (auto r = ready.cbegin(); r != ready.cend(); ++r) ra.append(QJsonObject{{"version", r.key().first}, {"reason", r.key().second}, {"machines", r.value()}});
            product["ready"] = ra;
        }
        if (!scheduled.isEmpty()) {
            QJsonArray sa;
            for (auto s = scheduled.cbegin(); s != scheduled.cend(); ++s) sa.append(QJsonObject{{"install_at", s.key()}, {"machines", s.value()}});
            product["scheduled"] = sa;
        }
        std::optional<updraft::Version> newest;
        for (auto a = p.attempts.cbegin(); a != p.attempts.cend(); ++a)
            if (const auto v = updraft::Version::parse(a.key()); v && (!newest || *newest < *v)) newest = v;
        if (newest) {
            const auto a = p.attempts.value(newest->toString());
            product["newest"] = QJsonObject{{"version", newest->toString()}, {"attempts", a.first}, {"failed", a.second},
                                            {"failure_rate", a.first ? double(a.second) / a.first : 0.0}};
        }
        out.append(product);
    }
    return {{"products", out}};
}

} // namespace

class TstFleet : public QObject {
    Q_OBJECT
private slots:
    // The std helpers give what the Qt code they replaced gave.
    void installGateOrder()
    {
        using updraft::agent::InstallGate;
        using namespace std::chrono;
        const updraft::base::TimePoint now = updraft::base::TimePoint(hours(500000));
        updraft::MaintenanceWindow closed;
        closed.enabled = true;
        closed.startMinute = 120;
        closed.endMinute = 180;
        InstallGate::Inputs in;
        in.now = now;
        QCOMPARE(InstallGate::decide(in).reason, std::string("approval"));              // ask mode, not approved
        in.automatic = true;
        QCOMPARE(InstallGate::decide(in).reason, std::string());                          // auto, no window
        in.publisherNext = now + hours(5);
        QCOMPARE(InstallGate::decide(in).reason, std::string("scheduled"));              // the publisher's date first
        QVERIFY(InstallGate::decide(in).until == now + hours(5));
        in.publisherNext.reset();
        in.automatic = false;
        in.since = now - hours(30);
        in.forceAfterHours = 24;
        QCOMPARE(InstallGate::decide(in).reason, std::string());                          // forced: the clock ran out
        in.floor = now - hours(10);
        QCOMPARE(InstallGate::decide(in).reason, std::string("approval"));              // ...counted from the floor
        QVERIFY(InstallGate::decide(in).until == now + hours(14));
        in.approved = true;
        in.chosen = now + hours(2);
        QCOMPARE(InstallGate::decide(in).reason, std::string("scheduled"));              // the user's time
        in.chosen = now - hours(1);
        QCOMPARE(InstallGate::decide(in).reason, std::string());
        in.chosen.reset();
        in.window = &closed;
        const auto w = InstallGate::decide(in);   // the window is in local time: check against its own answer
        QCOMPARE(w.reason, closed.contains(now) ? std::string() : std::string("window"));
        if (!w.reason.empty()) QVERIFY(w.until == closed.nextStart(now));
    }
    // No publisher schedule means "now", exactly: a later reading of the clock must not look like a publisher date.
    // Servers in the field hold command rows the Qt relay wrote: the std queue must write the same bytes.
    void commandQueueRowsKeepTheirFormat()
    {
        std::string err;
        const auto db = updraft::db::Database::open("sqlite://:memory:", &err);
        QVERIFY2(db, err.c_str());
        CommandQueue q(*db);
        QVERIFY(q.createTables(&err));
        const auto keys = crypto::generateKeyPair();
        auto c = installCommand(7, "2.0.0", "00112233aabbccdd");
        c.hostGroups = {"lab"};
        const auto now = updraft::base::Time::parseIso("2026-03-29T01:30:00.250Z").value();
        c.issued = now;
        c.expires = now + std::chrono::hours(1);
        std::string id;
        QCOMPARE(q.enqueue(signQ(c, keys.secretKey).toStdString(), now, &id), std::string());
        const auto row = db->queryRow("SELECT received, expires, targets FROM commands");
        QCOMPARE(row->text(0), std::string("2026-03-29T01:30:00Z"));
        QCOMPARE(row->text(1), std::string("2026-03-29T02:30:00Z"));
        QCOMPARE(row->text(2), std::string(R"({"all":false,"host_groups":["lab"],"machines":["00112233aabbccdd"]})"));
        QCOMPARE(q.deliverable("00112233aabbccdd", {}, 0, now).size(), std::size_t(1));
        QCOMPARE(q.deliverable("00112233aabbccdd", {}, 0, c.expires).size(), std::size_t(0));
        QCOMPARE(q.deliverable("ffffffffffffffff", {"lab"}, 0, now).size(), std::size_t(1));
    }

    // The std machine store writes the telemetry row the Qt one did (facts sorted, compact) and keeps its limits.
    void machineStoreRowsKeepTheirFormat()
    {
        std::string err;
        const auto db = updraft::db::Database::open("sqlite://:memory:", &err);
        QVERIFY2(db, err.c_str());
        QVERIFY(db->execute("CREATE TABLE machine_state (machine TEXT, product TEXT, received TEXT, platform TEXT, agent TEXT, host_groups TEXT, "
                            "installed TEXT, channel TEXT, install_mode TEXT, ready TEXT, ready_reason TEXT, install_at TEXT, delivery TEXT)"));
        MachineStore m(*db);
        QVERIFY(m.createTables(&err));
        const QJsonObject facts{{"z.n", 86400}, {"disk.free_gb", 41.5}, {"os.version", "macOS 27.2"}, {"ok", true}};
        const QJsonObject entry{{"type", "telemetry"}, {"machine", "00112233aabbccdd"}, {"platform", QString(45, u'p')}, {"agent", "1.2.0"},
                                {"host_groups", QJsonArray{"lab", "eu"}}, {"label", "Desk"}, {"facts", facts}};
        QVERIFY(m.storeTelemetry(updraft::QtJson::fromQt(entry), "2026-03-29T01:30:00Z"));
        const auto row = db->queryRow("SELECT platform, host_groups, facts FROM machine_telemetry");
        QCOMPARE(row->text(0), std::string(40, 'p'));
        QCOMPARE(row->text(1), std::string("lab,eu"));
        QCOMPARE(QByteArray::fromStdString(row->text(2)), QJsonDocument(facts).toJson(QJsonDocument::Compact));
        QCOMPARE(db->scalar("SELECT COUNT(*) FROM telemetry_history").value(), updraft::db::Value(std::int64_t(2)));   // the numbers only

        QJsonObject bad = entry;
        bad["facts"] = QJsonObject{{"bad key", 1}};
        QVERIFY(!m.storeTelemetry(updraft::QtJson::fromQt(bad), "2026-03-29T01:30:00Z"));
        bad["facts"] = QJsonObject{};
        bad["label"] = "two\nlines";
        QVERIFY(!m.storeTelemetry(updraft::QtJson::fromQt(bad), "2026-03-29T01:30:00Z"));
        const auto one = m.machine("00112233aabbccdd", updraft::base::Time::parseIso("2026-03-29T01:31:00Z").value());
        QCOMPARE(one["label"].asString(), std::string("Desk"));
        QCOMPARE(one["facts"]["agent.version"].asString(), std::string("1.2.0"));
        QVERIFY(m.machine("ffffffffffffffff", updraft::base::Time::now()).isNull());
    }

    // Install reports and state snapshots land in the rows the Qt server wrote; a bad entry is skipped, not fatal.
    void reportStoreRowsKeepTheirFormat()
    {
        std::string err;
        const auto db = updraft::db::Database::open("sqlite://:memory:", &err);
        QVERIFY2(db, err.c_str());
        MachineStore machines(*db);
        CommandQueue commands(*db);
        ReportStore reports(*db, machines, commands);
        QVERIFY(reports.createTables(&err) && machines.createTables(&err) && commands.createTables(&err));
        const QJsonArray entries{
            QJsonObject{{"machine", "00112233aabbccdd"}, {"product", "acme-app"}, {"version", "2.0.0"}, {"from", "1.0.0"}, {"outcome", "failed"},
                        {"error_code", "verify"}, {"automatic", true}, {"channel", QString(41, u'c')}},
            QJsonObject{{"machine", "00112233aabbccdd"}, {"product", "acme-app"}, {"version", "not a version"}, {"outcome", "failed"}},
            QJsonObject{{"type", "state"}, {"machine", "00112233aabbccdd"}, {"host_groups", QJsonArray{"lab"}},
                        {"products", QJsonArray{QJsonObject{{"product", "acme-app"}, {"installed", "1.0.0"}, {"ready", "2.0.0"},
                                                            {"ready_reason", "scheduled"}, {"install_at", "2026-03-29T03:00:00"}}}}},
            QJsonObject{{"type", "state"}, {"machine", "00112233aabbccdd"},
                        {"products", QJsonArray{QJsonObject{{"product", "acme-app"}, {"ready", "2.0.0"}, {"ready_reason", "because"}}}}}};
        const auto now = updraft::base::Time::parseIso("2026-03-29T01:30:00.250Z").value();
        QCOMPARE(reports.store(updraft::QtJson::fromQt(entries), now), 2);
        const auto r = db->queryRow("SELECT received, channel, automatic, rollback, error_code FROM reports");
        QCOMPARE(r->text(0), std::string("2026-03-29T01:30:00Z"));
        QCOMPARE(r->text(1), std::string(40, 'c'));
        QCOMPARE(r->integer(2), std::int64_t(1));
        QCOMPARE(r->integer(3), std::int64_t(0));
        QCOMPARE(r->text(4), std::string("verify"));
        const auto st = db->queryRow("SELECT host_groups, installed, ready, ready_reason, install_at FROM machine_state");
        QCOMPARE(st->text(0), std::string("lab"));
        QCOMPARE(st->text(3), std::string("scheduled"));
        QCOMPARE(st->text(4), std::string("2026-03-29T03:00:00"));   // a local time without a zone, as Qt accepted it
    }

    // FleetSummary gives what the Qt server's summary gave, for every filter, over reports and snapshots that reach
    // each branch (failures with and without a code, rollbacks, approvals, ready/scheduled, stale, channels).
    void fleetSummaryMatchesTheOldCode()
    {
        std::string err;
        const auto db = updraft::db::Database::open("sqlite://:memory:", &err);
        QVERIFY2(db, err.c_str());
        MachineStore machines(*db);
        CommandQueue commands(*db);
        ReportStore reports(*db, machines, commands);
        QVERIFY(reports.createTables(&err) && machines.createTables(&err) && commands.createTables(&err));
        const auto report = [](const char *m, const char *product, const char *version, const char *outcome, QJsonObject extra = {}) {
            extra.insert("machine", m);
            extra.insert("product", product);
            extra.insert("version", version);
            extra.insert("outcome", outcome);
            return extra;
        };
        const auto at = [](const char *iso) { return updraft::base::Time::parseIso(iso).value(); };
        QVERIFY(reports.store(updraft::QtJson::fromQt(QJsonArray{
                    report("aaaaaaaa01", "acme", "1.0.0", "succeeded", {{"channel", "stable"}}),
                    report("aaaaaaaa02", "acme", "1.0.0", "succeeded", {{"channel", "beta"}}),
                    report("aaaaaaaa03", "acme", "2.0.0", "failed", {{"from", "1.0.0"}, {"error_code", "verify"}, {"channel", "stable"}}),
                    report("aaaaaaaa04", "tool", "0.9.0", "succeeded")}), at("2026-01-01T10:00:00Z")) == 4);
        QVERIFY(reports.store(updraft::QtJson::fromQt(QJsonArray{
                    report("aaaaaaaa01", "acme", "2.0.0", "rolledback", {{"rollback", true}}),
                    report("aaaaaaaa02", "acme", "2.0.0", "succeeded"),
                    report("aaaaaaaa03", "acme", "2.0.0", "failed"),
                    report("aaaaaaaa03", "acme", "1.0.0", "succeeded", {{"kind", "rollback"}}),
                    report("aaaaaaaa05", "acme", "2.0.0", "awaiting-approval", {{"from", "1.0.0"}}),
                    QJsonObject{{"type", "state"}, {"machine", "aaaaaaaa06"},
                                {"products", QJsonArray{QJsonObject{{"product", "acme"}, {"installed", "1.0.0"}, {"channel", "stable"}, {"ready", "2.0.0"},
                                                                    {"ready_reason", "scheduled"}, {"install_at", "2026-03-29T03:00:00Z"}}}}},
                    QJsonObject{{"type", "state"}, {"machine", "aaaaaaaa07"},
                                {"products", QJsonArray{QJsonObject{{"product", "acme"}, {"channel", "beta"}, {"ready", "2.0.0"}, {"ready_reason", "approval"}}}}}}),
                              at("2026-03-28T10:00:00Z")) == 7);
        const QDateTime now(QDate(2026, 3, 29), QTime(12, 0), QTimeZone::UTC);
        struct Case { const char *product, *channel; int stale; };
        for (const Case &c : {Case{"", "", 7}, Case{"acme", "", 7}, Case{"acme", "stable", 7}, Case{"acme", "beta", 0}, Case{"tool", "", 400},
                              Case{"none", "", 7}, Case{"", "nightly", 7}}) {
            const QJsonObject expected = qtSummary(*db, c.product, c.channel, c.stale, now);
            const QJsonObject actual = updraft::QtJson::toQt(FleetSummary(*db).build({c.product, c.channel, c.stale}, updraft::QtTime::toStd(now))).toObject();
            QCOMPARE(QJsonDocument(actual).toJson(), QJsonDocument(expected).toJson());
        }
        const QJsonObject acme = qtSummary(*db, "acme", "", 0, now).value("products").toArray().at(0).toObject();   // the data reaches every branch
        QCOMPARE(acme.value("machines").toInt(), 6);
        QVERIFY(acme.contains("ready") && acme.contains("scheduled") && acme.contains("newest"));
        QVERIFY(!acme.value("stale").toArray().isEmpty() && !acme.value("failures").toArray().isEmpty());
    }

    void policyTargetFloor()
    {
        using namespace std::chrono;
        const updraft::base::TimePoint now = updraft::base::TimePoint(hours(500000));
        updraft::agent::PolicyTarget t;
        QVERIFY(t.nextAllowed(now) == now);
        updraft::agent::InstallGate::Inputs in;
        in.now = now;
        in.automatic = true;
        in.publisherNext = t.nextAllowed(now);
        QCOMPARE(updraft::agent::InstallGate::decide(in).reason, std::string());
        updraft::InstallSchedule s;
        s.notBefore = now + hours(3);
        t.publisher.push_back(s);
        QVERIFY(t.nextAllowed(now) == now + hours(3));
        QVERIFY(t.nextAllowed(now + hours(4)) == now + hours(4));
    }
    void holdRuleMerges()
    {
        using updraft::agent::HoldRule;
        struct Case { const char *oldV, *oldR, *newV, *newR; bool keepOld, keepSince, keepApproval; };
        const Case cases[] = {
            {"", "", "2.0.0", "approval", false, false, false},           // nothing waiting
            {"", "", "2.0.0", "rollout", false, false, false},
            {"2.0.0", "approval", "2.0.0", "window", false, true, true},  // same release, new reason
            {"2.0.0", "approval", "3.0.0", "approval", false, false, false},
            {"2.0.0", "approval", "3.0.0", "next", true, false, false},   // fetched ahead never replaces a real update
            {"2.0.0", "rollout", "3.0.0", "next", false, false, false},
            {"2.0.0", "next", "2.0.0", "approval", false, false, true},   // became this machine's update: clock restarts
            {"2.0.0", "next", "2.0.0", "rollout", false, true, true},
        };
        for (const Case &c : cases) {
            const auto m = HoldRule::merge(c.oldV, c.oldR, c.newV, c.newR);
            const QByteArray what = QByteArray(c.oldV) + '/' + c.oldR + " -> " + c.newV + '/' + c.newR;
            QVERIFY2(m.keepOld == c.keepOld && m.keepSince == c.keepSince && m.keepApproval == c.keepApproval, what.constData());
        }
    }
    void reportFactsMatchTheOldCode()
    {
        using updraft::agent::ReportFacts;
        const QByteArray key = "c29tZSBwdWJsaXNoZXIga2V5", id = "MACHINE-ID-1";
        const QByteArray old = QCryptographicHash::hash(key + '|' + id, QCryptographicHash::Sha256).toHex().left(32);
        QCOMPARE(QByteArray::fromStdString(ReportFacts::machineHash(key.toStdString(), id.toStdString())), old);
        const QList<QPair<const char *, const char *>> cases = {
            {"", ""}, {"resolve: no release", "resolve"}, {"verify: bad signature", "verify"}, {"download: HTTP 404", "download"},
            {"preflight: disk", "preflight"}, {"health check failed", "health"}, {"cancelled", "cancelled"},
            {"cancelled by user", "install"}, {"/Users/x/app: denied", "install"}, {"verifying", "install"}};
        for (const auto &[error, code] : cases) QCOMPARE(QString::fromStdString(ReportFacts::errorCode(error)), QString::fromLatin1(code));
    }
    void serverChecksTokensAndInput()
    {
        FleetServer s(serverOptions());
        QString err;
        QVERIFY2(FleetServerTest::start(s, &err), qPrintable(err));
        const QUrl base(QStringLiteral("http://127.0.0.1:%1").arg(s.port()));
        const QByteArray batch = "{\"reports\":[" + kGoodReport + "," + kBadMachine + "," + kBadOutcome + "]}";
        QCOMPARE(request("POST", base.resolved(QUrl("/v1/report")), {}, batch).status, 401);
        QCOMPARE(request("POST", base.resolved(QUrl("/v1/report")), "wrong", batch).status, 401);
        QCOMPARE(request("POST", base.resolved(QUrl("/v1/report")), "agents", "not json").status, 400);
        QByteArray many = "{\"reports\":[";
        for (int i = 0; i < 101; ++i) many += (i ? "," : "") + kGoodReport;
        QCOMPARE(request("POST", base.resolved(QUrl("/v1/report")), "agents", many + "]}").status, 413);
        const Http ok = request("POST", base.resolved(QUrl("/v1/report")), "agents", batch);
        QCOMPARE(ok.status, 200);
        QCOMPARE(ok.body.value("accepted").toInt(), 1);   // the malformed ones are skipped
        QCOMPARE(request("GET", base.resolved(QUrl("/admin/fleet")), "agents").status, 401);   // the report token is not an admin token
        const Http sum = request("GET", base.resolved(QUrl("/admin/fleet?product=acme-app")), "admin");
        QCOMPARE(sum.status, 200);
        QCOMPARE(productSummary(sum.body).value("machines").toInt(), 1);
    }

    void summaryCountsVersionsFailuresAndQuietMachines()
    {
        FleetServer s(serverOptions());
        QString err;
        QVERIFY(FleetServerTest::start(s, &err));
        const QUrl base(QStringLiteral("http://127.0.0.1:%1").arg(s.port()));
        auto rep = [](const char *machine, const char *from, const char *version, const char *outcome, const char *code = "", const char *kind = "update", const char *channel = "stable") {
            return QStringLiteral(R"({"machine":"%1","product":"acme-app","from":"%2","version":"%3","outcome":"%4","error_code":"%5","kind":"%6","channel":"%7","rollback":%8})")
                .arg(machine, from, version, outcome, code, kind, channel, QString(QLatin1String(kind) == u"rollback" ? "true" : "false")).toUtf8();
        };
        const QList<QByteArray> reports = {
            rep("aaaaaaaa", "", "1.0.0", "succeeded", "", "install"), rep("bbbbbbbb", "", "1.0.0", "succeeded", "", "install"),
            rep("cccccccc", "", "1.0.0", "succeeded", "", "install", "beta"),
            rep("aaaaaaaa", "1.0.0", "2.0.0", "succeeded"), rep("bbbbbbbb", "1.0.0", "2.0.0", "failed", "health"),
            rep("bbbbbbbb", "2.0.0", "1.0.0", "succeeded", "", "rollback"), rep("cccccccc", "1.0.0", "2.0.0", "succeeded", "", "update", "beta"),
        };
        QVERIFY(request("POST", base.resolved(QUrl("/v1/report")), "agents", "{\"reports\":[" + reports.join(',') + "]}").body.value("accepted").toInt() == 7);
        const QJsonObject p = productSummary(request("GET", base.resolved(QUrl("/admin/fleet?stale_days=7")), "admin").body);
        QCOMPARE(p.value("machines").toInt(), 3);
        QCOMPARE(p.value("versions").toArray(), (QJsonArray{QJsonObject{{"version", "1.0.0"}, {"machines", 1}}, QJsonObject{{"version", "2.0.0"}, {"machines", 2}}}));
        QCOMPARE(p.value("failures").toArray(), (QJsonArray{QJsonObject{{"version", "2.0.0"}, {"error_code", "health"}, {"count", 1}}}));
        QCOMPARE(p.value("rollbacks").toInt(), 1);
        QCOMPARE(p.value("newest").toObject().value("version").toString(), QString("2.0.0"));
        QCOMPARE(p.value("newest").toObject().value("attempts").toInt(), 3);
        QCOMPARE(p.value("newest").toObject().value("failed").toInt(), 1);
        QVERIFY(p.value("stale").toArray().isEmpty());
        // channel filter, and "not seen for 0 days" lists every machine
        const QJsonObject beta = productSummary(request("GET", base.resolved(QUrl("/admin/fleet?channel=beta&stale_days=-1")), "admin").body);
        QCOMPARE(beta.value("machines").toInt(), 1);
        QCOMPARE(beta.value("stale").toArray().size(), 1);
    }

    // install, then an update whose health check fails (rolled back automatically): three reports, none of which
    // carries a path, a user name, a host name or an error message
    void agentReportsEveryJob()
    {
        Fixture f;
        QVERIFY(f.init());
        FleetServer s(serverOptions());
        QString why, err;
        QVERIFY(FleetServerTest::start(s, &err));
        const auto v1 = f.makePackage("1.0.0", {{"app.txt", "one"}}, &why);
        const auto v2 = f.makePackage("2.0.0", {{"app.txt", "two"}}, &why);
        f.publish("1.0.0", v1);
        f.publish("2.0.0", v2);
        AgentConfig cfg = f.config({CMAKE_COMMAND_PATH, "-E", "true"});
        cfg.report.url = QStringLiteral("http://127.0.0.1:%1/v1/report").arg(s.port()).toStdString();
        cfg.report.token = "agents";
        cfg.report.state = false;   // these tests are about job reports
        {
            AgentEngine a(cfg);
            QVERIFY2(a.start(&engineErr), engineErr.c_str());
            f.setPolicy(1, "1.0.0");
            QVERIFY(runUntilIdle(a));
            QTRY_COMPARE_WITH_TIMEOUT(FleetServerTest::count(s), 1, 10000);
            QCOMPARE(updraft::QtJson::toQt(a.status()).toObject().value("reportsQueued").toInt(), 0);
        }
        cfg.products[0].healthCheck = {CMAKE_COMMAND_PATH, "-E", "false"};
        AgentEngine b(cfg);
        QVERIFY2(b.start(&engineErr), engineErr.c_str());
        f.setPolicy(2, "2.0.0");
        QVERIFY(runUntilIdle(b));
        QTRY_VERIFY_WITH_TIMEOUT(!b.busy(), 30000);
        QCOMPARE(f.installed(b.db()), QString("1.0.0"));
        QTRY_VERIFY_WITH_TIMEOUT(b.db().pendingReportCount() == 0 && FleetServerTest::count(s) > 0, 10000);

        const QJsonObject p = productSummary(request("GET", QUrl(QStringLiteral("http://127.0.0.1:%1/admin/fleet").arg(s.port())), "admin").body);
        QCOMPARE(p.value("machines").toInt(), 1);
        QCOMPARE(p.value("versions").toArray(), (QJsonArray{QJsonObject{{"version", "1.0.0"}, {"machines", 1}}}));
        QCOMPARE(p.value("failures").toArray(), (QJsonArray{QJsonObject{{"version", "2.0.0"}, {"error_code", "health"}, {"count", 1}}}));
        QCOMPARE(p.value("rollbacks").toInt(), 1);

        const QByteArray all = FleetServerTest::bodies(s);
        QVERIFY2(!all.contains(f.root.toUtf8()) && !all.contains(QDir::homePath().toUtf8()), all.constData());
        QVERIFY2(!all.contains(qgetenv("USER")) || qgetenv("USER").isEmpty(), all.constData());
        QVERIFY2(!all.contains("machine-1"), "the machine id itself is never sent, only a hash");
        QVERIFY2(!all.contains("health check failed"), "error messages stay on the machine; only the error code is sent");
    }

    // A snapshot of the machine travels beside the job reports, so the fleet view can say "412 machines have 2.0.0
    // downloaded, installing Saturday 02:00" before anything has installed.
    void machineStateReachesTheFleetView()
    {
        FleetServer s(serverOptions());
        QString err, why;
        QVERIFY(FleetServerTest::start(s, &err));
        Fixture f;
        QVERIFY(f.init());
        f.publish("1.0.0", f.makePackage("1.0.0", {{"app.txt", "one"}}, &why));
        f.publish("2.0.0", f.makePackage("2.0.0", {{"app.txt", "two"}}, &why));
        f.setPolicy(1, "1.0.0");
        AgentConfig cfg = f.config();
        cfg.report.url = QStringLiteral("http://127.0.0.1:%1/v1/report").arg(s.port()).toStdString();
        cfg.report.token = "agents";
        cfg.hostGroups = {"lab"};
        AgentEngine e(cfg);
        QVERIFY2(e.start(&engineErr), engineErr.c_str());
        QDateTime now(QDate(2026, 12, 16), QTime(12, 0));
        e.setClock([&] { return updraft::QtTime::toStd(now); });
        QVERIFY(runUntilIdle(e));
        // 2.0.0 is published for Saturday 03:00
        f.channelExtra = R"(,"install_at":"2026-12-19T03:00")";
        f.policyFormat = 2;
        f.setPolicy(2, "2.0.0", "1.0.0");
        QVERIFY(runUntilIdle(e));
        QTRY_VERIFY_WITH_TIMEOUT(e.db().pendingReportCount() == 0, 10000);

        const QJsonObject p = productSummary(request("GET", QUrl(QStringLiteral("http://127.0.0.1:%1/admin/fleet").arg(s.port())), "admin").body);
        QCOMPARE(p.value("machines").toInt(), 1);
        QCOMPARE(p.value("versions").toArray(), (QJsonArray{QJsonObject{{"version", "1.0.0"}, {"machines", 1}}}));
        QCOMPARE(p.value("ready").toArray(), (QJsonArray{QJsonObject{{"version", "2.0.0"}, {"reason", "scheduled"}, {"machines", 1}}}));
        const QJsonArray sched = p.value("scheduled").toArray();
        QCOMPARE(sched.size(), 1);
        QCOMPARE(QDateTime::fromString(sched.at(0).toObject().value("install_at").toString(), Qt::ISODate), QDateTime(QDate(2026, 12, 19), QTime(3, 0)));

        // nothing changed: asking again sends nothing
        const int bodies = FleetServerTest::count(s);
        QVERIFY(runUntilIdle(e));
        QTest::qWait(300);
        QCOMPARE(FleetServerTest::count(s), bodies);
        // it installs when its time comes: the snapshot follows and the "ready" row goes away
        now = QDateTime(QDate(2026, 12, 19), QTime(3, 5));
        e.reevaluate();
        QTRY_VERIFY_WITH_TIMEOUT(!e.busy() && f.installed(e.db()) == "2.0.0", 30000);
        QTRY_VERIFY_WITH_TIMEOUT(e.db().pendingReportCount() == 0 && FleetServerTest::count(s) > 0, 10000);
        QTRY_VERIFY_WITH_TIMEOUT(!productSummary(request("GET", QUrl(QStringLiteral("http://127.0.0.1:%1/admin/fleet").arg(s.port())), "admin").body).contains("ready"), 5000);
        const QJsonObject after = productSummary(request("GET", QUrl(QStringLiteral("http://127.0.0.1:%1/admin/fleet").arg(s.port())), "admin").body);
        QCOMPARE(after.value("versions").toArray(), (QJsonArray{QJsonObject{{"version", "2.0.0"}, {"machines", 1}}}));

        // what the snapshot carries: no paths, names or the machine id itself
        const QByteArray all = FleetServerTest::bodies(s);
        QVERIFY(all.contains("\"type\":\"state\"") && all.contains("\"host_groups\":[\"lab\"]"));
        QVERIFY2(!all.contains(f.root.toUtf8()) && !all.contains(QDir::homePath().toUtf8()) && !all.contains("machine-1"), all.constData());

        // the CLI prints it
        const auto r = ctl({"fleet", "status", "--server", QStringLiteral("http://127.0.0.1:%1").arg(s.port()), "--token", "admin"});
        QVERIFY2(r.first == 0, qPrintable(r.second));
    }

    void theServerRejectsMalformedSnapshots()
    {
        FleetServer s(serverOptions());
        QString err;
        QVERIFY(FleetServerTest::start(s, &err));
        const QUrl url(QStringLiteral("http://127.0.0.1:%1/v1/report").arg(s.port()));
        auto post = [&](const QByteArray &state) { return request("POST", url, "agents", "{\"reports\":[" + state + "]}").body.value("accepted").toInt(); };
        const QByteArray good = R"({"type":"state","machine":"0123456789abcdef","products":[{"product":"a","installed":"1.0.0","ready":"2.0.0","ready_reason":"scheduled","install_at":"2026-12-19T03:00:00Z"}]})";
        QCOMPARE(post(good), 1);
        QCOMPARE(post(R"({"type":"state","machine":"zz","products":[{"product":"a"}]})"), 0);                                                          // bad machine
        QCOMPARE(post(R"({"type":"state","machine":"0123456789abcdef","products":[]})"), 0);                                                            // empty
        QCOMPARE(post(R"({"type":"state","machine":"0123456789abcdef","products":[{"product":"a","ready":"2.0.0","ready_reason":"whenever"}]})"), 0);  // bad reason
        QCOMPARE(post(R"({"type":"state","machine":"0123456789abcdef","products":[{"product":"a","ready":"x","ready_reason":"window"}]})"), 0);         // bad version
        QCOMPARE(post(R"({"type":"state","machine":"0123456789abcdef","host_groups":["has space"],"products":[{"product":"a"}]})"), 0);                // bad group
        QCOMPARE(post(R"({"type":"state","machine":"0123456789abcdef","products":[{"product":"a","ready":"2.0.0","ready_reason":"window","install_at":"later"}]})"), 0);
        QCOMPARE(post(R"({"type":"state","machine":"0123456789abcdef","products":[{"product":"a","installed":"1.0.0","delivery":"vendor","ready":"2.0.0","ready_reason":"attended"}]})"), 1);
        QCOMPARE(post(R"({"type":"state","machine":"0123456789abcdef","products":[{"product":"a","delivery":"smuggled"}]})"), 0);
    }

    // Offline: reports wait in the state database, oldest first, at most 100; nothing is queued when reporting is off.
    void reportsWaitWhileTheServerIsDown()
    {
        Fixture f;
        QVERIFY(f.init());
        QString why, err;
        quint16 port = 0;
        {
            FleetServer probe(serverOptions());
            QVERIFY(FleetServerTest::start(probe, &err));
            port = probe.port();
        }   // closed again: nothing listens on `port` now
        const auto v1 = f.makePackage("1.0.0", {{"app.txt", "one"}}, &why);
        f.publish("1.0.0", v1);
        f.setPolicy(1, "1.0.0");
        AgentConfig cfg = f.config();
        cfg.report.url = QStringLiteral("http://127.0.0.1:%1/v1/report").arg(port).toStdString();
        cfg.report.token = "agents";
        cfg.report.state = false;   // these tests are about job reports
        AgentEngine e(cfg);
        QVERIFY2(e.start(&engineErr), engineErr.c_str());
        QVERIFY(runUntilIdle(e));   // install
        QVERIFY2(e.install("acme-app", "1.0.0", &engineErr), engineErr.c_str());   // repair: a second report
        QTRY_VERIFY_WITH_TIMEOUT(!e.busy(), 30000);
        QTRY_COMPARE_WITH_TIMEOUT(e.db().pendingReportCount(), 2, 5000);
        QTest::qWait(200);
        QCOMPARE(updraft::QtJson::toQt(e.status()).toObject().value("reportsQueued").toInt(), 2);

        FleetServer s(serverOptions(port));
        QVERIFY2(FleetServerTest::start(s, &err), qPrintable(err));
        QVERIFY(runUntilIdle(e));   // the next check sends what waited
        QTRY_COMPARE_WITH_TIMEOUT(e.db().pendingReportCount(), 0, 10000);
        QCOMPARE(FleetServerTest::count(s), 1);
        const QJsonArray sent = QJsonDocument::fromJson(QByteArray::fromStdString(s.receivedBodies().front())).object().value("reports").toArray();
        QCOMPARE(sent.size(), 2);
        QVERIFY(sent.at(0).toObject().value("automatic").toBool());    // oldest first: the policy's install ...
        QVERIFY(!sent.at(1).toObject().value("automatic").toBool());   // ... then the manual one

        // the cap
        for (int i = 0; i < 105; ++i) QVERIFY(e.db().queueReport("{\"n\":" + std::to_string(i) + "}", 100));
        QCOMPARE(e.db().pendingReportCount(), 100);
        QCOMPARE(e.db().pendingReports(1).at(0).second, std::string("{\"n\":5}"));   // the five oldest were dropped
    }

    // The console API: telemetry in, machines / detail / history / rules / compliance out; bad input changes nothing.
    void consoleApiStoresTelemetryAndEvaluatesRules()
    {
        FleetServer s(serverOptions());
        QString err;
        QVERIFY(FleetServerTest::start(s, &err));
        const QUrl base(QStringLiteral("http://127.0.0.1:%1").arg(s.port()));
        auto get = [&](const QString &path, const QByteArray &token = "admin") { return request("GET", base.resolved(QUrl(path)), token); };
        auto send = [&](const QByteArray &method, const QString &path, const QByteArray &body) {
            QNetworkAccessManager nam;
            QNetworkRequest r(base.resolved(QUrl(path)));
            r.setRawHeader("Authorization", "Bearer admin");
            QNetworkReply *rep = method == "PUT" ? nam.put(r, body) : nam.post(r, body);
            QEventLoop loop;
            QObject::connect(rep, &QNetworkReply::finished, &loop, &QEventLoop::quit);
            loop.exec();
            rep->deleteLater();
            return Http{rep->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt(), QJsonDocument::fromJson(rep->readAll()).object()};
        };
        auto report = [&](const QByteArray &entry) { return request("POST", base.resolved(QUrl("/v1/report")), "agents", "{\"reports\":[" + entry + "]}").body.value("accepted").toInt(); };

        QCOMPARE(get("/admin/machines", "wrong").status, 401);
        QCOMPARE(get("/admin/rules", "").status, 401);
        QCOMPARE(get("/admin/machines/zz").status, 404);

        const QByteArray rules = R"({"rules":[
            {"id":"disk","title":"At least 10 GB free","fact":"disk.free_gb","op":"ge","value":10},
            {"id":"agent","title":"Agent 1.0 or newer","fact":"agent.version","op":"version_ge","value":"1.0.0"}]})";
        QCOMPARE(send("PUT", "/admin/rules", rules).status, 200);
        QCOMPARE(get("/admin/rules").body.value("rules").toArray().size(), 2);
        // a bad rule set is refused whole: the old rules stay
        QCOMPARE(send("PUT", "/admin/rules", R"({"rules":[{"id":"x","title":"t","fact":"f","op":"nope"}]})").status, 400);
        QCOMPARE(send("PUT", "/admin/rules", R"({"rules":[{"id":"d","title":"t","fact":"f","op":"present"},{"id":"d","title":"t","fact":"f","op":"present"}]})").status, 400);
        QCOMPARE(get("/admin/rules").body.value("rules").toArray().size(), 2);

        const QByteArray good = R"({"type":"telemetry","machine":"0123456789abcdef0123456789abcdef","platform":"macos-arm64","agent":"0.1.0","host_groups":["lab"],"label":"Build Mac","hostname":"build-1","check_interval_minutes":60,"facts":{"disk.free_gb":4.5,"agent.uptime_s":120,"os.version":"macOS 27"}})";
        QCOMPARE(report(good), 1);
        QCOMPARE(report(R"({"type":"telemetry","machine":"0123456789abcdef0123456789abcdef","facts":{"nested":{"a":1}}})"), 0);   // not a scalar
        QCOMPARE(report(R"({"type":"telemetry","machine":"zz","facts":{}})"), 0);
        QCOMPARE(report(R"({"type":"telemetry","machine":"0123456789abcdef0123456789abcdef","facts":{"bad key":1}})"), 0);
        QCOMPARE(report(R"({"type":"telemetry","machine":"0123456789abcdef0123456789abcdef","label":"a\nb","facts":{}})"), 0);

        const QJsonArray machines = get("/admin/machines").body.value("machines").toArray();
        QCOMPARE(machines.size(), 1);
        const QJsonObject m = machines[0].toObject();
        QCOMPARE(m.value("label").toString(), QString("Build Mac"));
        QCOMPARE(m.value("presence").toString(), QString("Online"));
        QCOMPARE(m.value("compliance").toObject().value("pass").toInt(), 0);    // agent 0.1.0 is not >= 1.0.0, and disk 4.5 < 10
        QCOMPARE(m.value("compliance").toObject().value("fail").toInt(), 2);

        const QJsonObject detail = get("/admin/machines/0123456789abcdef0123456789abcdef").body;
        QCOMPARE(detail.value("facts").toObject().value("disk.free_gb").toDouble(), 4.5);
        QVERIFY(detail.value("findings").toArray().first().toObject().value("evidence").toString().contains("disk.free_gb"));
        const QJsonArray points = get("/admin/machines/0123456789abcdef0123456789abcdef?history=disk.free_gb").body.value("points").toArray();
        QCOMPARE(points.size(), 1);

        const QJsonObject comp = get("/admin/compliance").body;
        QCOMPARE(comp.value("machines").toInt(), 1);
        QCOMPARE(comp.value("rules").toArray().first().toObject().value("failing").toArray().size(), 1);
    }

    // Telemetry is opt-in, and the host name and label only go out with identify.
    void agentSendsTelemetryOnlyWhenOptedIn()
    {
        FleetServer s(serverOptions());
        QString err, why;
        QVERIFY(FleetServerTest::start(s, &err));
        Fixture f;
        QVERIFY(f.init());
        f.publish("1.0.0", f.makePackage("1.0.0", {{"app.txt", "one"}}, &why));
        f.setPolicy(1, "1.0.0");
        AgentConfig cfg = f.config();
        cfg.report.url = QStringLiteral("http://127.0.0.1:%1/v1/report").arg(s.port()).toStdString();
        cfg.report.token = "agents";
        cfg.report.label = "Front desk";
        {   // off by default: no telemetry entry
            AgentEngine e(cfg);
            QVERIFY2(e.start(&engineErr), engineErr.c_str());
            QVERIFY(runUntilIdle(e));
            QTRY_VERIFY_WITH_TIMEOUT(e.db().pendingReportCount() == 0 && FleetServerTest::count(s) > 0, 10000);
            QVERIFY(!FleetServerTest::bodies(s).contains("telemetry"));
        }
        s.clearReceivedBodies();
        cfg.report.telemetry = true;
        {   // on, anonymous
            AgentEngine e(cfg);
            QVERIFY2(e.start(&engineErr), engineErr.c_str());
            QVERIFY(runUntilIdle(e));
            QTRY_VERIFY_WITH_TIMEOUT(e.db().pendingReportCount() == 0 && FleetServerTest::bodies(s).contains("telemetry"), 10000);
            const QByteArray all = FleetServerTest::bodies(s);
            QVERIFY2(all.contains("disk.free_gb") && all.contains("agent.version"), all.constData());
            QVERIFY2(!all.contains("Front desk") && !all.contains("hostname"), all.constData());
        }
        s.clearReceivedBodies();
        cfg.report.identify = true;
        cfg.stateDir = (f.root + "/state2").toStdString();   // a fresh agent, so the once-per-interval throttle does not hold it back
        QDir().mkpath(QString::fromStdString(cfg.stateDir));
        AgentEngine e(cfg);
        QVERIFY2(e.start(&engineErr), engineErr.c_str());
        QVERIFY(runUntilIdle(e));
        QTRY_VERIFY_WITH_TIMEOUT(e.db().pendingReportCount() == 0 && FleetServerTest::bodies(s).contains("hostname"), 10000);
        QVERIFY(FleetServerTest::bodies(s).contains("Front desk"));
    }

    // server (relay) -> agent: a command signed by the publisher installs; forged, replayed, expired and foreign ones do nothing
    void signedCommandsReachTheAgentAndOnlyValidOnesRun()
    {
        FleetServer s(serverOptions());
        QString err, why;
        QVERIFY(FleetServerTest::start(s, &err));
        Fixture f;
        QVERIFY(f.init());
        f.publish("1.0.0", f.makePackage("1.0.0", {{"app.txt", "one"}}, &why));
        f.publish("2.0.0", f.makePackage("2.0.0", {{"app.txt", "two"}}, &why));
        f.publish("3.0.0", f.makePackage("3.0.0", {{"app.txt", "three"}}, &why));
        f.setPolicy(1, "1.0.0");
        AgentConfig cfg = f.config();
        cfg.report.url = QStringLiteral("http://127.0.0.1:%1/v1/report").arg(s.port()).toStdString();
        cfg.report.token = "agents";
        cfg.report.state = false;
        cfg.report.commands = true;
        const QUrl base(QStringLiteral("http://127.0.0.1:%1").arg(s.port()));
        auto post = [&](const QByteArray &envelope) { return request("POST", base.resolved(QUrl("/admin/commands")), "admin", envelope); };
        const QString me = machineHashOf(cfg);

        AgentEngine e(cfg);
        QVERIFY2(e.start(&engineErr), engineErr.c_str());
        QVERIFY(runUntilIdle(e));
        QCOMPARE(f.installed(e.db()), QString("1.0.0"));

        // the server takes only well-formed envelopes
        QCOMPARE(post("not json").status, 400);
        QCOMPARE(post(R"({"payload":"e30=","signature":"x"})").status, 400);

        // not for this machine, forged (wrong key), expired: the server relays what it can route; the agent refuses all three
        const auto other = crypto::generateKeyPair();
        auto expired = installCommand(3, "3.0.0", me);
        expired.issued = updraft::base::Time::now() - std::chrono::hours(48);
        expired.expires = expired.issued + std::chrono::minutes(1);
        QCOMPARE(post(signQ(installCommand(1, "3.0.0", "0000000000000000"), f.keys.secretKey)).status, 200);
        QCOMPARE(post(signQ(installCommand(2, "3.0.0", me), other.secretKey)).status, 200);
        QCOMPARE(post(signQ(expired, f.keys.secretKey)).status, 400);   // the relay drops an already expired one
        QVERIFY(runUntilIdle(e));
        QCOMPARE(f.installed(e.db()), QString("1.0.0"));
        QCOMPARE(e.db().settingNumber("command.serial"), qint64(0));   // none of those counted

        // the genuine one installs, and its result reaches the server
        QCOMPARE(post(signQ(installCommand(10, "2.0.0", me), f.keys.secretKey)).status, 200);
        QVERIFY(runUntilIdle(e));
        QTRY_COMPARE_WITH_TIMEOUT(f.installed(e.db()), QString("2.0.0"), 30000);
        QTRY_VERIFY_WITH_TIMEOUT(!e.busy(), 30000);
        QCOMPARE(e.db().settingNumber("command.serial"), qint64(10));
        QJsonObject cmds = request("GET", base.resolved(QUrl("/admin/commands")), "admin").body;
        QTRY_VERIFY_WITH_TIMEOUT((cmds = request("GET", base.resolved(QUrl("/admin/commands")), "admin").body, [&] {
            for (const QJsonValue &v : cmds.value("commands").toArray())
                if (v.toObject().value("id").toString() == "cmd-10") return v.toObject().value("applied").toInt() == 1;
            return false;
        }()), 10000);

        // replay: the same serial again, and an older one, are ignored even though they are validly signed
        QCOMPARE(post(signQ(installCommand(10, "3.0.0", me, "cmd-replay"), f.keys.secretKey)).status, 400);   // duplicate serial at the relay
        QCOMPARE(post(signQ(installCommand(5, "3.0.0", me), f.keys.secretKey)).status, 200);
        QVERIFY(runUntilIdle(e));
        QCOMPARE(e.db().settingNumber("command.serial"), qint64(10));   // serial 5 never ran
        for (const QJsonValue &h : updraft::QtJson::toQt(e.history(50)).toArray()) QVERIFY(h.toObject().value("version").toString() != "3.0.0");
        // a fast push does not outlive the signed policy: the next check puts the machine back to what the policy says
        QCOMPARE(f.installed(e.db()), QString("1.0.0"));
    }

    // A last serial the agent cannot read is not "no commands yet": a validly signed command must still not run, or an
    // old one could replay.
    void anUnreadableSerialRefusesCommands()
    {
        FleetServer s(serverOptions());
        QString err, why;
        QVERIFY(FleetServerTest::start(s, &err));
        Fixture f;
        QVERIFY(f.init());
        f.publish("1.0.0", f.makePackage("1.0.0", {{"app.txt", "one"}}, &why));
        f.publish("2.0.0", f.makePackage("2.0.0", {{"app.txt", "two"}}, &why));
        f.setPolicy(1, "1.0.0");
        AgentConfig cfg = f.config();
        cfg.report.url = QStringLiteral("http://127.0.0.1:%1/v1/report").arg(s.port()).toStdString();
        cfg.report.token = "agents";
        cfg.report.state = false;
        cfg.report.commands = true;
        const QUrl base(QStringLiteral("http://127.0.0.1:%1").arg(s.port()));
        AgentEngine e(cfg);
        QVERIFY2(e.start(&engineErr), engineErr.c_str());
        QVERIFY(runUntilIdle(e));
        QVERIFY(e.db().setSetting("command.serial", "12x"));
        QCOMPARE(request("POST", base.resolved(QUrl("/admin/commands")), "admin", signQ(installCommand(10, "2.0.0", machineHashOf(cfg)), f.keys.secretKey)).status, 200);
        e.checkNow();
        QVERIFY(runUntilIdle(e));
        QTRY_VERIFY_WITH_TIMEOUT([&] {
            for (const QJsonValue &h : updraft::QtJson::toQt(e.history(50)).toArray()) if (h.toObject().value("message").toString().contains("command serial")) return true;
            return false;
        }(), 15000);
        QCOMPARE(f.installed(e.db()), QString("1.0.0"));
        QCOMPARE(e.db().setting("command.serial"), std::string("12x"));
    }

    void commandsAreIgnoredWhenTheAgentDidNotOptIn()
    {
        FleetServer s(serverOptions());
        QString err, why;
        QVERIFY(FleetServerTest::start(s, &err));
        Fixture f;
        QVERIFY(f.init());
        f.publish("1.0.0", f.makePackage("1.0.0", {{"app.txt", "one"}}, &why));
        f.publish("2.0.0", f.makePackage("2.0.0", {{"app.txt", "two"}}, &why));
        f.setPolicy(1, "1.0.0");
        AgentConfig cfg = f.config();
        cfg.report.url = QStringLiteral("http://127.0.0.1:%1/v1/report").arg(s.port()).toStdString();
        cfg.report.token = "agents";
        const QUrl base(QStringLiteral("http://127.0.0.1:%1").arg(s.port()));
        QCOMPARE(request("POST", base.resolved(QUrl("/admin/commands")), "admin", signQ(installCommand(1, "2.0.0", machineHashOf(cfg)), f.keys.secretKey)).status, 200);
        AgentEngine e(cfg);   // report.commands is off
        QVERIFY2(e.start(&engineErr), engineErr.c_str());
        QVERIFY(runUntilIdle(e));
        QCOMPARE(f.installed(e.db()), QString("1.0.0"));
    }

    void nothingIsQueuedWhenReportingIsOff()
    {
        Fixture f;
        QVERIFY(f.init());
        QString why, err;
        const auto v1 = f.makePackage("1.0.0", {{"app.txt", "one"}}, &why);
        f.publish("1.0.0", v1);
        f.setPolicy(1, "1.0.0");
        AgentEngine e(f.config());
        QVERIFY2(e.start(&engineErr), engineErr.c_str());
        QVERIFY(runUntilIdle(e));
        QCOMPARE(f.installed(e.db()), QString("1.0.0"));
        QCOMPARE(e.db().pendingReportCount(), 0);
        QVERIFY(!updraft::QtJson::toQt(e.status()).toObject().contains("reportsQueued"));
    }

    void fleetStatusAndRolloutWarning()
    {
        FleetServer s(serverOptions());
        QString err;
        QVERIFY(FleetServerTest::start(s, &err));
        const QString base = QStringLiteral("http://127.0.0.1:%1").arg(s.port());
        QByteArray batch = "{\"reports\":[";
        for (int i = 0; i < 10; ++i) {
            const bool fails = i < 2;
            batch += (i ? "," : "") + QStringLiteral(R"({"machine":"%1","product":"acme-app","from":"1.0.0","version":"2.0.0","channel":"stable","kind":"update","outcome":"%2","error_code":"%3","rollback":false})")
                                          .arg(QString::number(0x10000000 + i, 16), fails ? "failed" : "succeeded", fails ? "download" : "").toUtf8();
        }
        QCOMPARE(request("POST", QUrl(base + "/v1/report"), "agents", batch + "]}").body.value("accepted").toInt(), 10);

        auto r = ctl({"fleet", "status", "--server", base, "--token", "admin"});
        QVERIFY2(r.first == 0, qPrintable(r.second));
        QVERIFY2(r.second.contains("acme-app: 10 machine(s)"), qPrintable(r.second));
        QVERIFY2(r.second.contains("2.0.0 ×8") && r.second.contains("1.0.0 ×2"), qPrintable(r.second));
        QVERIFY2(r.second.contains("newest 2.0.0: 10 attempt(s), 2 failed (20%)") && r.second.contains("consider pausing"), qPrintable(r.second));
        QVERIFY2(r.second.contains("2.0.0 download ×2"), qPrintable(r.second));
        r = ctl({"fleet", "status", "--server", base, "--token", "nope"});
        QVERIFY(r.first != 0 && r.second.contains("refused the token"));

        // policy rollout checks the fleet first and warns (it still writes the policy: the publisher decides)
        Fixture f;
        QVERIFY(f.init());
        QVERIFY(writeFile(f.root + "/pub.key", crypto::toBase64(f.keys.secretKey).toUtf8()));
        const QString policy = f.root + "/channels.json";
        r = ctl({"policy", "promote", "acme-app", "2.0.0", "--file", policy, "--rollout", "10", "--key", f.root + "/pub.key"});
        QVERIFY2(r.first == 0, qPrintable(r.second));
        r = ctl({"policy", "rollout", "acme-app", "50", "--file", policy, "--key", f.root + "/pub.key", "--fleet-server", base, "--fleet-token", "admin"});
        QVERIFY2(r.first == 0, qPrintable(r.second));
        QVERIFY2(r.second.contains("warning: acme-app newest 2.0.0") && r.second.contains("20%"), qPrintable(r.second));
        QVERIFY(readAll(policy).contains("\"rollout_pct\": 50") || readAll(policy).contains("\"rollout_pct\":50"));
    }
};

QTEST_GUILESS_MAIN(TstFleet)
#include "tst_fleet.moc"
