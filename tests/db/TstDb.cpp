#include "support/Log.h"
#include "support/Test.h"
#include "updraft/db/Database.h"
#include "updraft/db/Engine.h"
#include "updraft/db/Migrator.h"
#include "updraft/db/Savepoint.h"
#include "updraft/db/Sql.h"
#include "updraft/db/Transaction.h"
#ifdef UPDRAFT_HAVE_POSTGRES
#include "updraft/db_postgres/PostgresDriver.h"
#endif

#include <cstdlib>

using namespace updraft::db;

// The same checks run on every engine; PostgreSQL only when UPDRAFT_TEST_PG_URL names a scratch database.
class TstDb
{
    static std::unique_ptr<Database> sqlite()
    {
        std::string err;
        auto db = Database::open("sqlite::memory:", &err);

        if (!db)
        {
            ::updraft::test::Log::warning("%s", err.c_str());
        }

        return db;
    }

    static void exercise(Database& db)
    {
        db.execute("DROP TABLE IF EXISTS t_items");
        REQUIRE_MESSAGE(
            db.execute(
                "CREATE TABLE t_items (id $ID, name TEXT NOT NULL UNIQUE, qty INTEGER, price $REAL, data $BLOB)"),
            db.lastError().c_str());

        const auto id1 = db.insert("INSERT INTO t_items(name, qty, price, data) VALUES (?,?,?,?)",
                                   { std::string("bolt"), std::int64_t(7), 1.5, Blob{ 0, 1, 255 } });

        REQUIRE_MESSAGE(id1.has_value(), db.lastError().c_str());

        const auto id2 =
            db.insert("INSERT INTO t_items(name, qty) VALUES (?,?)", { std::string("nut"), std::int64_t(3) });

        REQUIRE((id2 && *id2 > *id1));

        const auto row = db.queryRow("SELECT name, qty, price, data FROM t_items WHERE id = ?", { *id1 });

        REQUIRE(row);
        UPDRAFT_COMPARE(row->text(0), std::string("bolt"));
        UPDRAFT_COMPARE(row->integer(1), std::int64_t(7));
        UPDRAFT_COMPARE(row->real(2), 1.5);
        UPDRAFT_COMPARE(row->blob(3), (Blob{ 0, 1, 255 }));
        UPDRAFT_COMPARE(row->indexOf("qty"), 1);

        const auto nut = db.queryRow("SELECT price, data FROM t_items WHERE id = ?", { *id2 });

        REQUIRE((nut && nut->isNull(0) && nut->isNull(1)));

        // upsert keeps one row per key
        REQUIRE(
            db.execute("INSERT INTO t_items(name, qty) VALUES (?,?) ON CONFLICT(name) DO UPDATE SET qty = excluded.qty",
                       { std::string("bolt"), std::int64_t(9) }));
        UPDRAFT_COMPARE(std::get<std::int64_t>(*db.scalar("SELECT COUNT(*) FROM t_items")), std::int64_t(2));
        UPDRAFT_COMPARE(db.queryRow("SELECT qty FROM t_items WHERE name = ?", { std::string("bolt") })->integer(0),
                        std::int64_t(9));

        // a unique violation is an error, not a crash, and leaves the connection usable
        REQUIRE(!db.execute("INSERT INTO t_items(name) VALUES (?)", { std::string("nut") }));
        REQUIRE(!db.lastError().empty());
        REQUIRE(db.queryRow("SELECT 1"));

        REQUIRE(db.execute("DELETE FROM t_items WHERE qty > ?", { std::int64_t(5) }));
        UPDRAFT_COMPARE(db.changes(), std::int64_t(1));

        {
            // a failed statement inside a savepoint does not spoil the transaction
            Transaction tx(db);

            {
                Savepoint sp(db);

                REQUIRE(!db.execute("INSERT INTO t_items(name) VALUES (?)", { std::string("nut") }));
            }

            REQUIRE(db.execute("UPDATE t_items SET qty = 4 WHERE name = 'nut'"));

            {
                Savepoint sp(db);

                REQUIRE(db.execute("UPDATE t_items SET qty = 5 WHERE name = 'nut'"));
                REQUIRE(sp.release());
            }

            REQUIRE(tx.commit());
            UPDRAFT_COMPARE(db.queryRow("SELECT qty FROM t_items WHERE name = 'nut'")->integer(0), std::int64_t(5));
        }

        {
            // uncommitted transaction rolls back
            Transaction tx(db);

            REQUIRE(tx.started());
            REQUIRE(db.execute("DELETE FROM t_items"));
        }

        UPDRAFT_COMPARE(std::get<std::int64_t>(*db.scalar("SELECT COUNT(*) FROM t_items")), std::int64_t(1));

        {
            Transaction tx(db);

            REQUIRE(db.execute("DELETE FROM t_items"));
            REQUIRE(tx.commit());
        }

        UPDRAFT_COMPARE(std::get<std::int64_t>(*db.scalar("SELECT COUNT(*) FROM t_items")), std::int64_t(0));
        db.execute("DROP TABLE t_items");
    }

public:
    void sqliteSuite()
    {
        auto db = sqlite();

        REQUIRE((db && db->isOpen()));
        UPDRAFT_COMPARE(int(db->engine()), int(Engine::Sqlite));
        exercise(*db);
    }

    void postgresSuite()
    {
        const char* url = std::getenv("UPDRAFT_TEST_PG_URL");

#ifndef UPDRAFT_HAVE_POSTGRES
        UPDRAFT_SKIP("built without PostgreSQL support");
#else
        updraft::db::PostgresDriver::install();
#endif

        if (!url)
        {
            UPDRAFT_SKIP("set UPDRAFT_TEST_PG_URL to run against PostgreSQL");
        }

        std::string err;
        auto db = Database::open(url, &err);

        REQUIRE_MESSAGE(db, err.c_str());
        exercise(*db);
    }

    void placeholdersAndTokens()
    {
        UPDRAFT_COMPARE(Sql::forEngine("a $ID, b $BLOB, c $REAL", Engine::Sqlite),
                        std::string("a INTEGER PRIMARY KEY, b BLOB, c REAL"));
        UPDRAFT_COMPARE(Sql::forEngine("a $ID, b $BLOB, c $REAL", Engine::Postgres),
                        std::string("a BIGSERIAL PRIMARY KEY, b BYTEA, c DOUBLE PRECISION"));
    }

    void badUrl()
    {
        std::string err;

        REQUIRE(!Database::open("mysql://x", &err));
        REQUIRE(err.find("no driver") != std::string::npos);
        REQUIRE(!err.empty());
        REQUIRE(!Database::open("sqlite:", &err));
    }

    void migrations()
    {
        const Migrator migrator(
            { { "CREATE TABLE a (id $ID, v TEXT)" }, { "CREATE INDEX idx_a ON a(v)" }, { "CREATE TABLE b (id $ID)" } });
        auto db = sqlite();
        std::string err;

        REQUIRE_MESSAGE(migrator.migrate(*db, 2, &err), err.c_str());
        UPDRAFT_COMPARE(migrator.currentVersion(*db), 2);
        REQUIRE(migrator.migrate(*db, migrator.latestVersion(), &err));
        UPDRAFT_COMPARE(migrator.currentVersion(*db), 3);
        REQUIRE(db->execute("INSERT INTO b DEFAULT VALUES"));

        const Migrator older({ { "CREATE TABLE a (id $ID, v TEXT)" } }); // this build knows only v1

        REQUIRE(!older.migrate(*db, 1, &err));
        REQUIRE(err.find("newer") != std::string::npos);
    }

    void failedStepRollsBack()
    {
        const Migrator migrator({ { "CREATE TABLE a (id $ID)", "NOT SQL" } });
        auto db = sqlite();
        std::string err;

        REQUIRE(!migrator.migrate(*db, 1, &err));
        UPDRAFT_COMPARE(migrator.currentVersion(*db), 0);
        REQUIRE(!db->execute("INSERT INTO a DEFAULT VALUES")); // the table was rolled back too
    }
};

UPDRAFT_CASE(TstDb, sqliteSuite)
UPDRAFT_CASE(TstDb, postgresSuite)
UPDRAFT_CASE(TstDb, placeholdersAndTokens)
UPDRAFT_CASE(TstDb, badUrl)
UPDRAFT_CASE(TstDb, migrations)
UPDRAFT_CASE(TstDb, failedStepRollsBack)
