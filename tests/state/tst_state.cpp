#include "updraft/state/StateDb.h"

#include <QTemporaryDir>
#include <QtTest>

using namespace updraft;

namespace {
std::string path(const QTemporaryDir &dir) { return dir.filePath("s.db").toStdString(); }
base::TimePoint utc(int y, unsigned mo, unsigned d, int h, int mi, int s, int ms = 0)
{
    using namespace std::chrono;
    return sys_days(year(y) / month(mo) / day(d)) + hours(h) + minutes(mi) + seconds(s) + milliseconds(ms);
}
} // namespace

class TstState : public QObject {
    Q_OBJECT
private slots:
    void migrateFromEmpty()
    {
        QTemporaryDir dir;
        StateDb db;
        QVERIFY2(db.open(path(dir)), db.lastError().c_str());
        QCOMPARE(db.schemaVersion(), StateDb::latestSchemaVersion());

        QCOMPARE(db.connection().queryRow("PRAGMA journal_mode")->text(0), std::string("wal"));
        QCOMPARE(db.connection().queryRow("PRAGMA foreign_keys")->integer(0), std::int64_t(1));
    }

    // Agents in the field hold databases with these timestamps: UTC ISO 8601 with milliseconds and a Z.
    void storedTimeFormatIsStable()
    {
        QTemporaryDir dir;
        StateDb db;
        QVERIFY(db.open(path(dir)));
        QVERIFY(db.addEvent("info", "p", "m"));
        const QString ts = QString::fromStdString(db.connection().queryRow("SELECT ts FROM events")->text(0));
        QVERIFY2(QRegularExpression(QStringLiteral("^\\d{4}-\\d{2}-\\d{2}T\\d{2}:\\d{2}:\\d{2}\\.\\d{3}Z$")).match(ts).hasMatch(),
                 qPrintable(ts));
        db.connection().execute("UPDATE events SET ts = '2026-03-29T01:30:00.250Z'");
        QCOMPARE(*db.recentEvents(1).at(0).ts, utc(2026, 3, 29, 1, 30, 0, 250));
    }

    void reopenIsNoop()
    {
        QTemporaryDir dir;
        {
            StateDb db;
            QVERIFY(db.open(path(dir)));
            QVERIFY(db.setSetting("interval", "3600"));
        }
        StateDb db;
        QVERIFY2(db.open(path(dir)), db.lastError().c_str());
        QCOMPARE(db.schemaVersion(), StateDb::latestSchemaVersion());
        QCOMPARE(db.settingNumber("interval"), std::int64_t(3600));
    }

    void upgradeFromOlderSchema()
    {
        QTemporaryDir dir;
        {
            StateDb db;
            QVERIFY(db.open(path(dir), 1));
            QCOMPARE(db.schemaVersion(), 1);
            QVERIFY(db.addEvent("info", "", "from v1"));
        }
        StateDb db;
        QVERIFY2(db.open(path(dir)), db.lastError().c_str());
        QCOMPARE(db.schemaVersion(), StateDb::latestSchemaVersion());
        QVERIFY(db.connection().queryRow("SELECT name FROM sqlite_master WHERE type='index' AND name='idx_events_ts'"));
        QCOMPARE(db.recentEvents().front().message, std::string("from v1"));
    }

    void rejectsNewerSchema()
    {
        QTemporaryDir dir;
        {
            StateDb db;
            QVERIFY(db.open(path(dir)));
            QVERIFY(db.connection().execute("UPDATE schema_version SET version = 999"));
        }
        StateDb db;
        QVERIFY(!db.open(path(dir)));
        QVERIFY(db.lastError().find("newer") != std::string::npos);
    }

    void jobTimesAndTypicalDuration()
    {
        QTemporaryDir dir;
        StateDb db;
        QVERIFY(db.open(path(dir)));
        QCOMPARE(db.typicalJobSeconds("acme"), -1.0);
        const auto setTimes = [&](int id, const std::string &start, const std::string &end) {
            QVERIFY(db.connection().execute("UPDATE jobs SET started = ?, finished = ? WHERE id = ?", {start, end, std::int64_t(id)}));
        };
        const double secs[] = {10, 30, 20, 400};
        for (int i = 0; i < 4; ++i) {
            const int id = db.createJob("acme", "update", "1.0.0", "2.0.0");
            QVERIFY(db.updateJob(id, i == 3 ? "failed" : "succeeded"));
            setTimes(id, "2026-12-17T10:00:00.000Z", base::Time::toIso(utc(2026, 12, 17, 10, 0, 0) + std::chrono::milliseconds(qint64(secs[i] * 1000)), true));
        }
        const int running = db.createJob("acme", "update", "2.0.0", "3.0.0");
        const auto jobs = db.recentJobs(10);
        QCOMPARE(jobs.size(), std::size_t(5));
        QCOMPARE(jobs.front().id, running);                    // newest first
        QVERIFY(jobs.front().started);
        QCOMPARE(jobs.front().seconds(), -1.0);                // still running
        QCOMPARE(jobs[1].seconds(), 400.0);
        QCOMPARE(db.typicalJobSeconds("acme"), 20.0);          // median of the successful ones; the failure does not count
        QCOMPARE(db.typicalJobSeconds("other"), -1.0);
    }

    void policySerialIsMonotonic()
    {
        QTemporaryDir dir;
        StateDb db;
        QVERIFY(db.open(path(dir)));
        QVERIFY(!db.currentPolicySerial());
        QCOMPARE(db.storePolicy(10, "{\"serial\":10}"), StateDb::PolicyStore::Stored);
        QCOMPARE(db.storePolicy(10, "{\"serial\":10}"), StateDb::PolicyStore::Unchanged);
        QCOMPARE(db.storePolicy(10, "{\"serial\":10,\"x\":1}"), StateDb::PolicyStore::RejectedConflict);
        QCOMPARE(db.storePolicy(9, "{\"serial\":9}"), StateDb::PolicyStore::RejectedOlder);
        QCOMPARE(*db.currentPolicySerial(), std::int64_t(10));
        QCOMPARE(db.storePolicy(11, "{\"serial\":11}"), StateDb::PolicyStore::Stored);
        QCOMPARE(db.currentPolicyJson(), std::string("{\"serial\":11}"));
    }

    void productsAndEvents()
    {
        QTemporaryDir dir;
        StateDb db;
        QVERIFY(db.open(path(dir)));
        ProductRecord p;
        p.name = "acme-app";
        p.installDir = "/opt/acme";
        p.installedVersion = "1.4.1";
        QVERIFY(db.upsertProduct(p));
        p.previousVersion = p.installedVersion;
        p.installedVersion = "1.4.2";
        QVERIFY(db.upsertProduct(p));
        const auto got = db.product("acme-app");
        QVERIFY(got);
        QCOMPARE(got->installedVersion, std::string("1.4.2"));
        QCOMPARE(got->previousVersion, std::string("1.4.1"));
        QVERIFY(got->updatedAt);
        QCOMPARE(db.products().size(), std::size_t(1));
        QVERIFY(!db.product("nope"));

        QVERIFY(db.addEvent("info", "acme-app", "a"));
        QVERIFY(db.addEvent("error", "", "b"));
        const auto ev = db.recentEvents(10);
        QCOMPARE(ev.size(), std::size_t(2));
        QCOMPARE(ev.front().message, std::string("b"));
    }

    // Rows written by the earlier Qt StateDb read back the same: Qt's ISO reader took these forms too.
    void readsTimesInEveryStoredForm()
    {
        QTemporaryDir dir;
        StateDb db;
        QVERIFY(db.open(path(dir)));
        const int id = db.createJob("acme", "update", "1.0.0", "2.0.0");
        QVERIFY(db.updateJob(id, "succeeded", "done", 1.0));
        const struct { const char *text; base::TimePoint at; } forms[] = {
            {"2026-12-17T10:00:00.000Z", utc(2026, 12, 17, 10, 0, 0)},
            {"2026-12-17T10:00:00Z", utc(2026, 12, 17, 10, 0, 0)},
            {"2026-12-17T11:30:00.500+01:30", utc(2026, 12, 17, 10, 0, 0, 500)},
        };
        for (const auto &f : forms) {
            QVERIFY(db.connection().execute("UPDATE jobs SET finished = ? WHERE id = ?", {std::string(f.text), std::int64_t(id)}));
            QVERIFY2(db.lastInstalled("acme", "2.0.0") == f.at, f.text);
        }
        QVERIFY(!db.lastInstalled("acme", "3.0.0"));
        QVERIFY(db.connection().execute("UPDATE jobs SET finished = NULL WHERE id = ?", {std::int64_t(id)}));
        QVERIFY(!db.job(id)->finished);
        // the stored form is the one the Qt code wrote: milliseconds and a Z
        QVERIFY(db.updateJob(id, "failed"));
        const std::string stored = db.connection().queryRow("SELECT finished FROM jobs WHERE id = ?", {std::int64_t(id)})->text(0);
        QVERIFY2(QRegularExpression(QStringLiteral("^\\d{4}-\\d{2}-\\d{2}T\\d{2}:\\d{2}:\\d{2}\\.\\d{3}Z$")).match(QString::fromStdString(stored)).hasMatch(), stored.c_str());
    }

    // Settings the Qt code stored (numbers, JSON, cleared to an empty string) read back as their text; numbers read as Qt did.
    void settingsReadAsStoredText()
    {
        QTemporaryDir dir;
        StateDb db;
        QVERIFY(db.open(path(dir)));
        QVERIFY(db.connection().execute("INSERT INTO settings(key, value) VALUES ('command.serial', '42'), ('pending.a', '{\"x\":1}'), "
                                        "('self.bad.a', ''), ('n.space', ' 7 '), ('n.plus', '+8'), ('n.neg', '-9'), "
                                        "('n.junk', '12abc'), ('n.big', '99999999999999999999'), ('n.float', '1.5'), ('n.sign', '-')"));
        QCOMPARE(db.setting("command.serial"), std::string("42"));
        QCOMPARE(db.setting("pending.a"), std::string("{\"x\":1}"));
        QCOMPARE(db.setting("self.bad.a"), std::string());
        QCOMPARE(db.setting("absent"), std::string());
        const struct { const char *key; std::int64_t want; } numbers[] = {
            {"command.serial", 42}, {"self.bad.a", 0}, {"absent", 0}, {"n.space", 7}, {"n.plus", 8}, {"n.neg", -9},
            {"n.junk", 0}, {"n.big", 0}, {"n.float", 0}, {"n.sign", 0},
        };
        for (const auto &n : numbers) {
            QCOMPARE(db.settingNumber(n.key), n.want);
            QCOMPARE(db.settingNumber(n.key), QString::fromStdString(db.setting(n.key)).toLongLong());   // as the agent read it
        }
        QVERIFY(db.setSetting("self.bad.a", "2.0.0"));
        QVERIFY(db.setSetting("self.bad.a", ""));
        QCOMPARE(db.connection().queryRow("SELECT value FROM settings WHERE key = 'self.bad.a'")->text(0), std::string());
    }

    // The policy document is kept byte for byte (its signature covers the bytes), even when it is not UTF-8.
    void policyBytesRoundTrip()
    {
        QTemporaryDir dir;
        StateDb db;
        QVERIFY(db.open(path(dir)));
        const std::string body("{\"serial\":1}\r\n\xff\x00tail", 20);
        QCOMPARE(db.storePolicy(1, body, "W/\"e\""), StateDb::PolicyStore::Stored);
        QCOMPARE(db.currentPolicyJson(), body);
        QCOMPARE(db.storePolicy(1, body), StateDb::PolicyStore::Unchanged);
    }

    void journalAndInstallLogKeepOrder()
    {
        QTemporaryDir dir;
        StateDb db;
        QVERIFY(db.open(path(dir)));
        const int job = db.createJob("acme", "install", "", "1.0.0");
        QVERIFY(db.appendJournal(job, 2, "copy", "{\"b\":1}", "[]", "pending"));
        QVERIFY(db.appendJournal(job, 1, "mkdir", "{\"a\":\"é\"}", "[{\"k\":\"rmdir\"}]", "done"));
        QVERIFY(db.setJournalStatus(job, 2, "done"));
        QVERIFY(!db.setJournalStatus(job, 9, "done"));
        const auto rows = db.journal(job);
        QCOMPARE(rows.size(), std::size_t(2));
        QCOMPARE(rows[0].seq, 1);
        QCOMPARE(rows[0].argsJson, std::string("{\"a\":\"é\"}"));
        QCOMPARE(rows[1].status, std::string("done"));
        QVERIFY(db.clearJournal(job));
        QVERIFY(db.journal(job).empty());

        const std::vector<InstallLogRow> log{{"file", "/opt/acme/b", ""}, {"dir", "/opt/acme", "owned"}, {"envvar", "ACME", "1"}};
        QVERIFY(db.replaceInstallLog("acme", "1.0.0", log));
        const auto got = db.installLog("acme", "1.0.0");
        QCOMPARE(got.size(), log.size());
        for (std::size_t i = 0; i < log.size(); ++i) {
            QCOMPARE(got[i].kind, log[i].kind);
            QCOMPARE(got[i].target, log[i].target);
            QCOMPARE(got[i].meta, log[i].meta);
        }
        QVERIFY(db.installLog("acme", "2.0.0").empty());
        QVERIFY(db.clearInstallLog("acme", "1.0.0"));
        QVERIFY(db.installLog("acme", "1.0.0").empty());
    }

    void twoInstancesUseSeparateConnections()
    {
        QTemporaryDir dir;
        StateDb a, b;
        QVERIFY(a.open(path(dir)));
        QVERIFY(b.open(path(dir)));
        QVERIFY(a.setSetting("k", "v"));
        QCOMPARE(b.setting("k"), std::string("v"));
    }
};

QTEST_GUILESS_MAIN(TstState)
#include "tst_state.moc"
