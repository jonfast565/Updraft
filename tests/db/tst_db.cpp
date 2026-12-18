#include "updraft/db/Database.h"

#ifdef UPDRAFT_HAVE_POSTGRES
#include "updraft/db_postgres/PostgresDriver.h"
#endif

#include <QtTest>

#include <cstdlib>

using namespace updraft::db;

// The same checks run on every engine; PostgreSQL only when UPDRAFT_TEST_PG_URL names a scratch database.
class TstDb : public QObject {
    Q_OBJECT

    static std::unique_ptr<Database> sqlite()
    {
        std::string err;
        auto db = Database::open("sqlite::memory:", &err);
        if (!db) qWarning("%s", err.c_str());
        return db;
    }

    static void exercise(Database &db)
    {
        db.execute("DROP TABLE IF EXISTS t_items");
        QVERIFY2(db.execute("CREATE TABLE t_items (id $ID, name TEXT NOT NULL UNIQUE, qty INTEGER, price $REAL, data $BLOB)"),
                 db.lastError().c_str());

        const auto id1 = db.insert("INSERT INTO t_items(name, qty, price, data) VALUES (?,?,?,?)",
                                   {std::string("bolt"), std::int64_t(7), 1.5, Blob{0, 1, 255}});
        QVERIFY2(id1.has_value(), db.lastError().c_str());
        const auto id2 = db.insert("INSERT INTO t_items(name, qty) VALUES (?,?)", {std::string("nut"), std::int64_t(3)});
        QVERIFY(id2 && *id2 > *id1);

        const auto row = db.queryRow("SELECT name, qty, price, data FROM t_items WHERE id = ?", {*id1});
        QVERIFY(row);
        QCOMPARE(row->text(0), std::string("bolt"));
        QCOMPARE(row->integer(1), std::int64_t(7));
        QCOMPARE(row->real(2), 1.5);
        QCOMPARE(row->blob(3), (Blob{0, 1, 255}));
        QCOMPARE(row->indexOf("qty"), 1);

        const auto nut = db.queryRow("SELECT price, data FROM t_items WHERE id = ?", {*id2});
        QVERIFY(nut && nut->isNull(0) && nut->isNull(1));

        // upsert keeps one row per key
        QVERIFY(db.execute("INSERT INTO t_items(name, qty) VALUES (?,?) ON CONFLICT(name) DO UPDATE SET qty = excluded.qty",
                           {std::string("bolt"), std::int64_t(9)}));
        QCOMPARE(std::get<std::int64_t>(*db.scalar("SELECT COUNT(*) FROM t_items")), std::int64_t(2));
        QCOMPARE(db.queryRow("SELECT qty FROM t_items WHERE name = ?", {std::string("bolt")})->integer(0), std::int64_t(9));

        // a unique violation is an error, not a crash, and leaves the connection usable
        QVERIFY(!db.execute("INSERT INTO t_items(name) VALUES (?)", {std::string("nut")}));
        QVERIFY(!db.lastError().empty());
        QVERIFY(db.queryRow("SELECT 1"));

        QVERIFY(db.execute("DELETE FROM t_items WHERE qty > ?", {std::int64_t(5)}));
        QCOMPARE(db.changes(), std::int64_t(1));

        {   // a failed statement inside a savepoint does not spoil the transaction
            Transaction tx(db);
            {
                Savepoint sp(db);
                QVERIFY(!db.execute("INSERT INTO t_items(name) VALUES (?)", {std::string("nut")}));
            }
            QVERIFY(db.execute("UPDATE t_items SET qty = 4 WHERE name = 'nut'"));
            {
                Savepoint sp(db);
                QVERIFY(db.execute("UPDATE t_items SET qty = 5 WHERE name = 'nut'"));
                QVERIFY(sp.release());
            }
            QVERIFY(tx.commit());
            QCOMPARE(db.queryRow("SELECT qty FROM t_items WHERE name = 'nut'")->integer(0), std::int64_t(5));
        }
        {   // uncommitted transaction rolls back
            Transaction tx(db);
            QVERIFY(tx.started());
            QVERIFY(db.execute("DELETE FROM t_items"));
        }
        QCOMPARE(std::get<std::int64_t>(*db.scalar("SELECT COUNT(*) FROM t_items")), std::int64_t(1));
        {
            Transaction tx(db);
            QVERIFY(db.execute("DELETE FROM t_items"));
            QVERIFY(tx.commit());
        }
        QCOMPARE(std::get<std::int64_t>(*db.scalar("SELECT COUNT(*) FROM t_items")), std::int64_t(0));
        db.execute("DROP TABLE t_items");
    }

private slots:
    void sqliteSuite()
    {
        auto db = sqlite();
        QVERIFY(db && db->isOpen());
        QCOMPARE(int(db->engine()), int(Engine::Sqlite));
        exercise(*db);
    }
    void postgresSuite()
    {
        const char *url = std::getenv("UPDRAFT_TEST_PG_URL");
#ifndef UPDRAFT_HAVE_POSTGRES
        QSKIP("built without PostgreSQL support");
#else
        updraft::db::PostgresDriver::install();
#endif
        if (!url) QSKIP("set UPDRAFT_TEST_PG_URL to run against PostgreSQL");
        std::string err;
        auto db = Database::open(url, &err);
        QVERIFY2(db, err.c_str());
        exercise(*db);
    }
    void placeholdersAndTokens()
    {
        QCOMPARE(Sql::forEngine("a $ID, b $BLOB, c $REAL", Engine::Sqlite), std::string("a INTEGER PRIMARY KEY, b BLOB, c REAL"));
        QCOMPARE(Sql::forEngine("a $ID, b $BLOB, c $REAL", Engine::Postgres),
                 std::string("a BIGSERIAL PRIMARY KEY, b BYTEA, c DOUBLE PRECISION"));
    }
    void badUrl()
    {
        std::string err;
        QVERIFY(!Database::open("mysql://x", &err));
        QVERIFY(err.find("no driver") != std::string::npos);
        QVERIFY(!err.empty());
        QVERIFY(!Database::open("sqlite:", &err));
    }
    void migrations()
    {
        const Migrator m({{"CREATE TABLE a (id $ID, v TEXT)"}, {"CREATE INDEX idx_a ON a(v)"}, {"CREATE TABLE b (id $ID)"}});
        auto db = sqlite();
        std::string err;
        QVERIFY2(m.migrate(*db, 2, &err), err.c_str());
        QCOMPARE(m.currentVersion(*db), 2);
        QVERIFY(m.migrate(*db, m.latestVersion(), &err));
        QCOMPARE(m.currentVersion(*db), 3);
        QVERIFY(db->execute("INSERT INTO b DEFAULT VALUES"));

        const Migrator older({{"CREATE TABLE a (id $ID, v TEXT)"}});   // this build knows only v1
        QVERIFY(!older.migrate(*db, 1, &err));
        QVERIFY(err.find("newer") != std::string::npos);
    }
    void failedStepRollsBack()
    {
        const Migrator m({{"CREATE TABLE a (id $ID)", "NOT SQL"}});
        auto db = sqlite();
        std::string err;
        QVERIFY(!m.migrate(*db, 1, &err));
        QCOMPARE(m.currentVersion(*db), 0);
        QVERIFY(!db->execute("INSERT INTO a DEFAULT VALUES"));   // the table was rolled back too
    }
};

QTEST_APPLESS_MAIN(TstDb)
#include "tst_db.moc"
