#include "Migrations.h"

namespace updraft::migrations
{

const std::vector<std::vector<std::string>>& all()
{
    static const std::vector<std::vector<std::string>> list =
    {
        // v1: base schema
        {
            R"(CREATE TABLE products (
                id $ID,
                name TEXT NOT NULL UNIQUE,
                install_dir TEXT,
                channel TEXT NOT NULL DEFAULT 'stable',
                installed_version TEXT,
                previous_version TEXT,
                state TEXT NOT NULL DEFAULT 'idle',
                updated_at TEXT NOT NULL))",
            R"(CREATE TABLE releases_cache (
                product TEXT NOT NULL,
                version TEXT NOT NULL,
                manifest_json $BLOB NOT NULL,
                etag TEXT,
                fetched_at TEXT NOT NULL,
                PRIMARY KEY (product, version)))",
            R"(CREATE TABLE policy (
                id INTEGER PRIMARY KEY CHECK (id = 1),
                serial INTEGER NOT NULL,
                json $BLOB NOT NULL,
                etag TEXT,
                fetched_at TEXT NOT NULL))",
            R"(CREATE TABLE downloads (
                id $ID,
                url TEXT NOT NULL,
                dest TEXT NOT NULL,
                size INTEGER,
                received INTEGER NOT NULL DEFAULT 0,
                sha256 TEXT,
                state TEXT NOT NULL,
                attempts INTEGER NOT NULL DEFAULT 0,
                last_error TEXT))",
            R"(CREATE TABLE packages (
                product TEXT NOT NULL,
                version TEXT NOT NULL,
                platform TEXT NOT NULL,
                path TEXT NOT NULL,
                sha256 TEXT NOT NULL,
                kept INTEGER NOT NULL DEFAULT 0,
                PRIMARY KEY (product, version, platform)))",
            R"(CREATE TABLE jobs (
                id $ID,
                product TEXT NOT NULL,
                kind TEXT NOT NULL CHECK (kind IN ('install','update','rollback','uninstall')),
                from_ver TEXT,
                to_ver TEXT,
                state TEXT NOT NULL,
                progress $REAL NOT NULL DEFAULT 0,
                phase TEXT,
                started TEXT,
                finished TEXT,
                error TEXT))",
            R"(CREATE TABLE journal (
                job_id INTEGER NOT NULL REFERENCES jobs(id) ON DELETE CASCADE,
                seq INTEGER NOT NULL,
                op TEXT NOT NULL,
                args_json TEXT NOT NULL,
                undo_json TEXT,
                status TEXT NOT NULL,
                PRIMARY KEY (job_id, seq)))",
            R"(CREATE TABLE install_log (
                id $ID,
                product TEXT NOT NULL,
                version TEXT NOT NULL,
                kind TEXT NOT NULL,
                target TEXT NOT NULL,
                meta TEXT))",
            R"(CREATE TABLE events (
                id $ID,
                ts TEXT NOT NULL,
                level TEXT NOT NULL,
                product TEXT,
                message TEXT NOT NULL))",
            R"(CREATE TABLE settings (
                key TEXT PRIMARY KEY,
                value TEXT))",
        },
        // v2: indexes for common lookups
        {
            "CREATE INDEX idx_events_ts ON events(ts)",
            "CREATE INDEX idx_jobs_product ON jobs(product, id)",
            "CREATE INDEX idx_install_log_product ON install_log(product, version)",
        },
        // v3: fleet reports waiting to be sent (oldest first)
        {
            R"(CREATE TABLE report_outbox (
                id $ID,
                ts TEXT NOT NULL,
                body TEXT NOT NULL))",
        },
    };

    return list;
}

} // namespace updraft::migrations
