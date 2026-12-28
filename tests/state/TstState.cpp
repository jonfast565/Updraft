#include "support/Regex.h"
#include "support/TempDir.h"
#include "support/Test.h"
#include "support/TextOps.h"
#include "updraft/state/InstallLogRow.h"
#include "updraft/state/ProductRecord.h"
#include "updraft/state/StateDb.h"

#include <cstdint>
#include <string>

using namespace updraft;

namespace
{

std::string path(const ::updraft::test::TempDir& dir)
{
    return dir.filePath("s.db");
}

base::TimePoint utc(int y, unsigned mo, unsigned d, int h, int mi, int s, int ms = 0)
{
    using namespace std::chrono;

    return sys_days(year(y) / month(mo) / day(d)) + hours(h) + minutes(mi) + seconds(s) + milliseconds(ms);
}

}

class TstState
{
public:
    void migrateFromEmpty()
    {
        ::updraft::test::TempDir dir;
        StateDb db;

        REQUIRE_MESSAGE(db.open(path(dir)), db.lastError().c_str());
        UPDRAFT_COMPARE(db.schemaVersion(), StateDb::latestSchemaVersion());

        UPDRAFT_COMPARE(db.connection().queryRow("PRAGMA journal_mode")->text(0), std::string("wal"));
        UPDRAFT_COMPARE(db.connection().queryRow("PRAGMA foreign_keys")->integer(0), std::int64_t(1));
    }

    // Agents in the field hold databases with these timestamps: UTC ISO 8601 with milliseconds and a Z.
    void storedTimeFormatIsStable()
    {
        ::updraft::test::TempDir dir;
        StateDb db;

        REQUIRE(db.open(path(dir)));
        REQUIRE(db.addEvent("info", "p", "m"));

        const std::string ts = db.connection().queryRow("SELECT ts FROM events")->text(0);

        REQUIRE_MESSAGE(::updraft::test::Regex(std::string("^\\d{4}-\\d{2}-\\d{2}T\\d{2}:\\d{2}:\\d{2}\\.\\d{3}Z$"))
                            .match(ts)
                            .hasMatch(),
                        (ts).c_str());
        db.connection().execute("UPDATE events SET ts = '2026-03-29T01:30:00.250Z'");
        UPDRAFT_COMPARE(*db.recentEvents(1).at(0).ts, utc(2026, 3, 29, 1, 30, 0, 250));
    }

    void reopenIsNoop()
    {
        ::updraft::test::TempDir dir;

        {
            StateDb db;

            REQUIRE(db.open(path(dir)));
            REQUIRE(db.setSetting("interval", "3600"));
        }

        StateDb db;

        REQUIRE_MESSAGE(db.open(path(dir)), db.lastError().c_str());
        UPDRAFT_COMPARE(db.schemaVersion(), StateDb::latestSchemaVersion());
        UPDRAFT_COMPARE(db.settingNumber("interval"), std::int64_t(3600));
    }

    void upgradeFromOlderSchema()
    {
        ::updraft::test::TempDir dir;

        {
            StateDb db;

            REQUIRE(db.open(path(dir), 1));
            UPDRAFT_COMPARE(db.schemaVersion(), 1);
            REQUIRE(db.addEvent("info", "", "from v1"));
        }

        StateDb db;

        REQUIRE_MESSAGE(db.open(path(dir)), db.lastError().c_str());
        UPDRAFT_COMPARE(db.schemaVersion(), StateDb::latestSchemaVersion());
        REQUIRE(db.connection().queryRow("SELECT name FROM sqlite_master WHERE type='index' AND name='idx_events_ts'"));
        UPDRAFT_COMPARE(db.recentEvents().front().message, std::string("from v1"));
    }

    void refusesNewerSchema()
    {
        ::updraft::test::TempDir dir;

        {
            StateDb db;

            REQUIRE(db.open(path(dir)));
            REQUIRE(db.connection().execute("UPDATE schema_version SET version = 999"));
        }

        StateDb db;

        REQUIRE(!db.open(path(dir)));
        REQUIRE(db.lastError().find("newer") != std::string::npos);
    }

    void jobTimesAndTypicalDuration()
    {
        ::updraft::test::TempDir dir;
        StateDb db;

        REQUIRE(db.open(path(dir)));
        UPDRAFT_COMPARE(db.typicalJobSeconds("acme"), -1.0);

        const auto setTimes = [&](int id, const std::string& start, const std::string& end)
        {
            REQUIRE(db.connection().execute("UPDATE jobs SET started = ?, finished = ? WHERE id = ?",
                                            { start, end, std::int64_t(id) }));
        };

        const double secs[] = { 10, 30, 20, 400 };
        for (int i = 0; i < 4; ++i)
        {
            const int id = db.createJob("acme", "update", "1.0.0", "2.0.0");

            REQUIRE(db.updateJob(id, i == 3 ? "failed" : "succeeded"));
            setTimes(id, "2026-12-17T10:00:00.000Z",
                     base::Time::toIso(
                         utc(2026, 12, 17, 10, 0, 0) + std::chrono::milliseconds(std::int64_t(secs[i] * 1000)), true));
        }

        const int running = db.createJob("acme", "update", "2.0.0", "3.0.0");
        const auto jobs = db.recentJobs(10);

        UPDRAFT_COMPARE(jobs.size(), std::size_t(5));
        UPDRAFT_COMPARE(jobs.front().id, running); // newest first
        REQUIRE(jobs.front().started);
        UPDRAFT_COMPARE(jobs.front().seconds(), -1.0); // still running
        UPDRAFT_COMPARE(jobs[1].seconds(), 400.0);
        UPDRAFT_COMPARE(db.typicalJobSeconds("acme"),
                        20.0); // median of the successful ones; the failure does not count
        UPDRAFT_COMPARE(db.typicalJobSeconds("other"), -1.0);
    }

    // Which policy may follow which is AcceptedSerials' business: this keeps what it was given.
    void theLastPolicyIsKept()
    {
        ::updraft::test::TempDir dir;
        StateDb db;

        REQUIRE(db.open(path(dir)));
        REQUIRE(!db.currentPolicySerial());
        REQUIRE(db.storePolicy(10, "{\"serial\":10}"));
        REQUIRE(db.storePolicy(10, "{\"serial\":10}"));
        UPDRAFT_COMPARE(*db.currentPolicySerial(), std::int64_t(10));
        REQUIRE(db.storePolicy(11, "{\"serial\":11}"));
        UPDRAFT_COMPARE(*db.currentPolicySerial(), std::int64_t(11));
        UPDRAFT_COMPARE(db.currentPolicyJson(), std::string("{\"serial\":11}"));
    }

    void productsAndEvents()
    {
        ::updraft::test::TempDir dir;
        StateDb db;

        REQUIRE(db.open(path(dir)));

        ProductRecord record;
        record.name = "acme-app";
        record.installDir = "/opt/acme";
        record.installedVersion = "1.4.1";

        REQUIRE(db.upsertProduct(record));
        record.previousVersion = record.installedVersion;
        record.installedVersion = "1.4.2";
        REQUIRE(db.upsertProduct(record));

        const auto got = db.product("acme-app");

        REQUIRE(got);
        UPDRAFT_COMPARE(got->installedVersion, std::string("1.4.2"));
        UPDRAFT_COMPARE(got->previousVersion, std::string("1.4.1"));
        REQUIRE(got->updatedAt);
        UPDRAFT_COMPARE(db.products().size(), std::size_t(1));
        REQUIRE(!db.product("nope"));

        REQUIRE(db.addEvent("info", "acme-app", "a"));
        REQUIRE(db.addEvent("error", "", "b"));

        const auto ev = db.recentEvents(10);

        UPDRAFT_COMPARE(ev.size(), std::size_t(2));
        UPDRAFT_COMPARE(ev.front().message, std::string("b"));
    }

    void onlyTheNewestEventsStay()
    {
        ::updraft::test::TempDir dir;
        StateDb db;

        REQUIRE(db.open(path(dir)));
        REQUIRE(db.addEvent("info", "", "first"));
        db.connection().execute("UPDATE events SET id = 7");
        REQUIRE(db.addEvent("info", "", "second"));
        db.connection().execute("UPDATE events SET id = " + std::to_string(6 + StateDb::kMaxEvents) +
                                " WHERE message = 'second'");
        UPDRAFT_COMPARE(db.recentEvents(10).size(), std::size_t(2));
        REQUIRE(db.addEvent("info", "", "third"));

        const auto left = db.recentEvents(10);

        REQUIRE((left.size() == 2 && left[0].message == "third" && left[1].message == "second"));
    }

    // Rows written by the earlier Qt StateDb read back the same: Qt's ISO reader took these forms too.
    void readsTimesInEveryStoredForm()
    {
        ::updraft::test::TempDir dir;
        StateDb db;

        REQUIRE(db.open(path(dir)));

        const int id = db.createJob("acme", "update", "1.0.0", "2.0.0");

        REQUIRE(db.updateJob(id, "succeeded", "done", 1.0));

        const struct
        {
            const char* text;
            base::TimePoint at;
        } forms[] =
        {
            { "2026-12-17T10:00:00.000Z", utc(2026, 12, 17, 10, 0, 0) },
            { "2026-12-17T10:00:00Z", utc(2026, 12, 17, 10, 0, 0) },
            { "2026-12-17T11:30:00.500+01:30", utc(2026, 12, 17, 10, 0, 0, 500) },
        };

        for (const auto& f : forms)
        {
            REQUIRE(db.connection().execute("UPDATE jobs SET finished = ? WHERE id = ?",
                                            { std::string(f.text), std::int64_t(id) }));
            REQUIRE_MESSAGE(db.lastInstalled("acme", "2.0.0") == f.at, f.text);
        }

        REQUIRE(!db.lastInstalled("acme", "3.0.0"));
        REQUIRE(db.connection().execute("UPDATE jobs SET finished = NULL WHERE id = ?", { std::int64_t(id) }));
        REQUIRE(!db.job(id)->finished);

        // the stored form is the one the Qt code wrote: milliseconds and a Z
        REQUIRE(db.updateJob(id, "failed"));

        const std::string stored =
            db.connection().queryRow("SELECT finished FROM jobs WHERE id = ?", { std::int64_t(id) })->text(0);

        REQUIRE_MESSAGE(::updraft::test::Regex(std::string("^\\d{4}-\\d{2}-\\d{2}T\\d{2}:\\d{2}:\\d{2}\\.\\d{3}Z$"))
                            .match(stored)
                            .hasMatch(),
                        stored.c_str());
    }

    // Settings the Qt code stored (numbers, JSON, cleared to an empty string) read back as their text; numbers read as
    // Qt did.
    void settingsReadAsStoredText()
    {
        ::updraft::test::TempDir dir;
        StateDb db;

        REQUIRE(db.open(path(dir)));
        REQUIRE(db.connection().execute(
            "INSERT INTO settings(key, value) VALUES ('command.serial', '42'), ('pending.a', '{\"x\":1}'), "
            "('self.bad.a', ''), ('n.space', ' 7 '), ('n.plus', '+8'), ('n.neg', '-9'), "
            "('n.junk', '12abc'), ('n.big', '99999999999999999999'), ('n.float', '1.5'), ('n.sign', '-')"));
        UPDRAFT_COMPARE(db.setting("command.serial"), std::string("42"));
        UPDRAFT_COMPARE(db.setting("pending.a"), std::string("{\"x\":1}"));
        UPDRAFT_COMPARE(db.setting("self.bad.a"), std::string());
        UPDRAFT_COMPARE(db.setting("absent"), std::string());

        const struct
        {
            const char* key;
            std::int64_t want;
        } numbers[] =
        {
            { "command.serial", 42 },
            { "self.bad.a", 0 },
            { "absent", 0 },
            { "n.space", 7 },
            { "n.plus", 8 },
            { "n.neg", -9 },
            { "n.junk", 0 },
            { "n.big", 0 },
            { "n.float", 0 },
            { "n.sign", 0 },
        };

        for (const auto& n : numbers)
        {
            UPDRAFT_COMPARE(db.settingNumber(n.key), n.want);
            UPDRAFT_COMPARE(db.settingNumber(n.key),
                            ::updraft::test::TextOps::toInt(db.setting(n.key))); // as the agent read it
        }

        REQUIRE(db.setSetting("self.bad.a", "2.0.0"));
        REQUIRE(db.setSetting("self.bad.a", ""));
        UPDRAFT_COMPARE(db.connection().queryRow("SELECT value FROM settings WHERE key = 'self.bad.a'")->text(0),
                        std::string());
    }

    // The policy document is kept byte for byte (its signature covers the bytes), even when it is not UTF-8.
    void policyBytesRoundTrip()
    {
        ::updraft::test::TempDir dir;
        StateDb db;

        REQUIRE(db.open(path(dir)));

        const std::string body("{\"serial\":1}\r\n\xff\x00tail", 20);

        REQUIRE(db.storePolicy(1, body, "W/\"e\""));
        UPDRAFT_COMPARE(db.currentPolicyJson(), body);
        REQUIRE(db.storePolicy(1, body));
    }

    void journalAndInstallLogKeepOrder()
    {
        ::updraft::test::TempDir dir;
        StateDb db;

        REQUIRE(db.open(path(dir)));

        const int job = db.createJob("acme", "install", "", "1.0.0");

        REQUIRE(db.appendJournal(job, 2, "copy", "{\"b\":1}", "[]", "pending"));
        REQUIRE(db.appendJournal(job, 1, "mkdir", "{\"a\":\"é\"}", "[{\"k\":\"rmdir\"}]", "done"));
        REQUIRE(db.setJournalStatus(job, 2, "done"));
        REQUIRE(!db.setJournalStatus(job, 9, "done"));

        const auto rows = db.journal(job);

        UPDRAFT_COMPARE(rows.size(), std::size_t(2));
        UPDRAFT_COMPARE(rows[0].seq, 1);
        UPDRAFT_COMPARE(rows[0].argsJson, std::string("{\"a\":\"é\"}"));
        UPDRAFT_COMPARE(rows[1].status, std::string("done"));
        REQUIRE(db.clearJournal(job));
        REQUIRE(db.journal(job).empty());

        const std::vector<InstallLogRow> log
        {
            {
                "file",
                "/opt/acme/b",
                ""
            },
            {
                "dir",
                "/opt/acme",
                "owned"
            },
            {
                "envvar",
                "ACME",
                "1"
            }
        };

        REQUIRE(db.replaceInstallLog("acme", "1.0.0", log));

        const auto got = db.installLog("acme", "1.0.0");

        UPDRAFT_COMPARE(got.size(), log.size());

        for (std::size_t i = 0; i < log.size(); ++i)
        {
            UPDRAFT_COMPARE(got[i].kind, log[i].kind);
            UPDRAFT_COMPARE(got[i].target, log[i].target);
            UPDRAFT_COMPARE(got[i].meta, log[i].meta);
        }

        REQUIRE(db.installLog("acme", "2.0.0").empty());
        REQUIRE(db.clearInstallLog("acme", "1.0.0"));
        REQUIRE(db.installLog("acme", "1.0.0").empty());
    }

    void twoInstancesUseSeparateConnections()
    {
        ::updraft::test::TempDir dir;
        StateDb a;
        StateDb b;

        REQUIRE(a.open(path(dir)));
        REQUIRE(b.open(path(dir)));
        REQUIRE(a.setSetting("k", "v"));
        UPDRAFT_COMPARE(b.setting("k"), std::string("v"));
    }
};

UPDRAFT_CASE(TstState, migrateFromEmpty)
UPDRAFT_CASE(TstState, storedTimeFormatIsStable)
UPDRAFT_CASE(TstState, reopenIsNoop)
UPDRAFT_CASE(TstState, upgradeFromOlderSchema)
UPDRAFT_CASE(TstState, refusesNewerSchema)
UPDRAFT_CASE(TstState, jobTimesAndTypicalDuration)
UPDRAFT_CASE(TstState, theLastPolicyIsKept)
UPDRAFT_CASE(TstState, productsAndEvents)
UPDRAFT_CASE(TstState, readsTimesInEveryStoredForm)
UPDRAFT_CASE(TstState, onlyTheNewestEventsStay)
UPDRAFT_CASE(TstState, settingsReadAsStoredText)
UPDRAFT_CASE(TstState, policyBytesRoundTrip)
UPDRAFT_CASE(TstState, journalAndInstallLogKeepOrder)
UPDRAFT_CASE(TstState, twoInstancesUseSeparateConnections)
