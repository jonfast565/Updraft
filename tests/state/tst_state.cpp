#include "updraft/state/StateDb.h"

#include <QTemporaryDir>
#include <QtTest>

using namespace updraft;

class TstState : public QObject {
    Q_OBJECT
private slots:
    void migrateFromEmpty()
    {
        QTemporaryDir dir;
        StateDb db;
        QVERIFY2(db.open(dir.filePath("s.db")), qPrintable(db.lastError()));
        QCOMPARE(db.schemaVersion(), StateDb::latestSchemaVersion());

        QCOMPARE(db.connection().queryRow("PRAGMA journal_mode")->text(0), std::string("wal"));
        QCOMPARE(db.connection().queryRow("PRAGMA foreign_keys")->integer(0), std::int64_t(1));
    }

    // Agents in the field hold databases with these timestamps: UTC ISO 8601 with milliseconds and a Z.
    void storedTimeFormatIsStable()
    {
        QTemporaryDir dir;
        StateDb db;
        QVERIFY(db.open(dir.filePath("s.db")));
        QVERIFY(db.addEvent("info", "p", "m"));
        const QString ts = QString::fromStdString(db.connection().queryRow("SELECT ts FROM events")->text(0));
        QVERIFY2(QRegularExpression(QStringLiteral("^\\d{4}-\\d{2}-\\d{2}T\\d{2}:\\d{2}:\\d{2}\\.\\d{3}Z$")).match(ts).hasMatch(),
                 qPrintable(ts));
        db.connection().execute("UPDATE events SET ts = '2026-03-29T01:30:00.250Z'");
        QCOMPARE(db.recentEvents(1).at(0).ts, QDateTime(QDate(2026, 3, 29), QTime(1, 30, 0, 250), QTimeZone::UTC));
    }

    void reopenIsNoop()
    {
        QTemporaryDir dir;
        {
            StateDb db;
            QVERIFY(db.open(dir.filePath("s.db")));
            QVERIFY(db.setSetting("interval", 3600));
        }
        StateDb db;
        QVERIFY2(db.open(dir.filePath("s.db")), qPrintable(db.lastError()));
        QCOMPARE(db.schemaVersion(), StateDb::latestSchemaVersion());
        QCOMPARE(db.setting("interval").toInt(), 3600);
    }

    void upgradeFromOlderSchema()
    {
        QTemporaryDir dir;
        {
            StateDb db;
            QVERIFY(db.open(dir.filePath("s.db"), 1));
            QCOMPARE(db.schemaVersion(), 1);
            QVERIFY(db.addEvent("info", "", "from v1"));
        }
        StateDb db;
        QVERIFY2(db.open(dir.filePath("s.db")), qPrintable(db.lastError()));
        QCOMPARE(db.schemaVersion(), StateDb::latestSchemaVersion());
        QVERIFY(db.connection().queryRow("SELECT name FROM sqlite_master WHERE type='index' AND name='idx_events_ts'"));
        QCOMPARE(db.recentEvents().first().message, QStringLiteral("from v1"));
    }

    void rejectsNewerSchema()
    {
        QTemporaryDir dir;
        {
            StateDb db;
            QVERIFY(db.open(dir.filePath("s.db")));
            QVERIFY(db.connection().execute("UPDATE schema_version SET version = 999"));
        }
        StateDb db;
        QVERIFY(!db.open(dir.filePath("s.db")));
        QVERIFY(db.lastError().contains("newer"));
    }

    void jobTimesAndTypicalDuration()
    {
        QTemporaryDir dir;
        StateDb db;
        QVERIFY(db.open(dir.filePath("s.db")));
        QCOMPARE(db.typicalJobSeconds("acme"), -1.0);
        const auto setTimes = [&](int id, const QString &start, const QString &end) {
            QVERIFY(db.connection().execute("UPDATE jobs SET started = ?, finished = ? WHERE id = ?",
                                            {start.toStdString(), end.toStdString(), std::int64_t(id)}));
        };
        const double secs[] = {10, 30, 20, 400};
        for (int i = 0; i < 4; ++i) {
            const int id = db.createJob("acme", "update", "1.0.0", "2.0.0");
            QVERIFY(db.updateJob(id, i == 3 ? "failed" : "succeeded"));
            setTimes(id, "2026-12-17T10:00:00.000Z", QDateTime::fromString("2026-12-17T10:00:00.000Z", Qt::ISODateWithMs).addMSecs(qint64(secs[i] * 1000)).toString(Qt::ISODateWithMs));
        }
        const int running = db.createJob("acme", "update", "2.0.0", "3.0.0");
        const auto jobs = db.recentJobs(10);
        QCOMPARE(jobs.size(), 5);
        QCOMPARE(jobs.first().id, running);                    // newest first
        QVERIFY(jobs.first().started.isValid());
        QCOMPARE(jobs.first().seconds(), -1.0);                // still running
        QCOMPARE(jobs[1].seconds(), 400.0);
        QCOMPARE(db.typicalJobSeconds("acme"), 20.0);          // median of the successful ones; the failure does not count
        QCOMPARE(db.typicalJobSeconds("other"), -1.0);
    }

    void policySerialIsMonotonic()
    {
        QTemporaryDir dir;
        StateDb db;
        QVERIFY(db.open(dir.filePath("s.db")));
        QVERIFY(!db.currentPolicySerial());
        QCOMPARE(db.storePolicy(10, "{\"serial\":10}"), StateDb::PolicyStore::Stored);
        QCOMPARE(db.storePolicy(10, "{\"serial\":10}"), StateDb::PolicyStore::Unchanged);
        QCOMPARE(db.storePolicy(10, "{\"serial\":10,\"x\":1}"), StateDb::PolicyStore::RejectedConflict);
        QCOMPARE(db.storePolicy(9, "{\"serial\":9}"), StateDb::PolicyStore::RejectedOlder);
        QCOMPARE(*db.currentPolicySerial(), 10);
        QCOMPARE(db.storePolicy(11, "{\"serial\":11}"), StateDb::PolicyStore::Stored);
        QCOMPARE(db.currentPolicyJson(), QByteArray("{\"serial\":11}"));
    }

    void productsAndEvents()
    {
        QTemporaryDir dir;
        StateDb db;
        QVERIFY(db.open(dir.filePath("s.db")));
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
        QCOMPARE(got->installedVersion, QStringLiteral("1.4.2"));
        QCOMPARE(got->previousVersion, QStringLiteral("1.4.1"));
        QVERIFY(got->updatedAt.isValid());
        QCOMPARE(db.products().size(), 1);
        QVERIFY(!db.product("nope"));

        QVERIFY(db.addEvent("info", "acme-app", "a"));
        QVERIFY(db.addEvent("error", "", "b"));
        const auto ev = db.recentEvents(10);
        QCOMPARE(ev.size(), 2);
        QCOMPARE(ev.first().message, QStringLiteral("b"));
    }

    void twoInstancesUseSeparateConnections()
    {
        QTemporaryDir dir;
        StateDb a, b;
        QVERIFY(a.open(dir.filePath("s.db")));
        QVERIFY(b.open(dir.filePath("s.db")));
        QVERIFY(a.setSetting("k", "v"));
        QCOMPARE(b.setting("k").toString(), QStringLiteral("v"));
    }
};

QTEST_GUILESS_MAIN(TstState)
#include "tst_state.moc"
