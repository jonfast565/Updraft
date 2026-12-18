#include "Migrations.h"

namespace updraft::migrations {

const std::vector<QStringList> &all()
{
    static const std::vector<QStringList> m = {
        // v1: base schema
        {
            QStringLiteral(R"(CREATE TABLE products (
                id INTEGER PRIMARY KEY,
                name TEXT NOT NULL UNIQUE,
                install_dir TEXT,
                channel TEXT NOT NULL DEFAULT 'stable',
                installed_version TEXT,
                previous_version TEXT,
                state TEXT NOT NULL DEFAULT 'idle',
                updated_at TEXT NOT NULL))"),
            QStringLiteral(R"(CREATE TABLE releases_cache (
                product TEXT NOT NULL,
                version TEXT NOT NULL,
                manifest_json BLOB NOT NULL,
                etag TEXT,
                fetched_at TEXT NOT NULL,
                PRIMARY KEY (product, version)))"),
            QStringLiteral(R"(CREATE TABLE policy (
                id INTEGER PRIMARY KEY CHECK (id = 1),
                serial INTEGER NOT NULL,
                json BLOB NOT NULL,
                etag TEXT,
                fetched_at TEXT NOT NULL))"),
            QStringLiteral(R"(CREATE TABLE downloads (
                id INTEGER PRIMARY KEY,
                url TEXT NOT NULL,
                dest TEXT NOT NULL,
                size INTEGER,
                received INTEGER NOT NULL DEFAULT 0,
                sha256 TEXT,
                state TEXT NOT NULL,
                attempts INTEGER NOT NULL DEFAULT 0,
                last_error TEXT))"),
            QStringLiteral(R"(CREATE TABLE packages (
                product TEXT NOT NULL,
                version TEXT NOT NULL,
                platform TEXT NOT NULL,
                path TEXT NOT NULL,
                sha256 TEXT NOT NULL,
                kept INTEGER NOT NULL DEFAULT 0,
                PRIMARY KEY (product, version, platform)))"),
            QStringLiteral(R"(CREATE TABLE jobs (
                id INTEGER PRIMARY KEY,
                product TEXT NOT NULL,
                kind TEXT NOT NULL CHECK (kind IN ('install','update','rollback','uninstall')),
                from_ver TEXT,
                to_ver TEXT,
                state TEXT NOT NULL,
                progress REAL NOT NULL DEFAULT 0,
                phase TEXT,
                started TEXT,
                finished TEXT,
                error TEXT))"),
            QStringLiteral(R"(CREATE TABLE journal (
                job_id INTEGER NOT NULL REFERENCES jobs(id) ON DELETE CASCADE,
                seq INTEGER NOT NULL,
                op TEXT NOT NULL,
                args_json TEXT NOT NULL,
                undo_json TEXT,
                status TEXT NOT NULL,
                PRIMARY KEY (job_id, seq)))"),
            QStringLiteral(R"(CREATE TABLE install_log (
                id INTEGER PRIMARY KEY,
                product TEXT NOT NULL,
                version TEXT NOT NULL,
                kind TEXT NOT NULL,
                target TEXT NOT NULL,
                meta TEXT))"),
            QStringLiteral(R"(CREATE TABLE events (
                id INTEGER PRIMARY KEY,
                ts TEXT NOT NULL,
                level TEXT NOT NULL,
                product TEXT,
                message TEXT NOT NULL))"),
            QStringLiteral(R"(CREATE TABLE settings (
                key TEXT PRIMARY KEY,
                value TEXT))"),
        },
        // v2: indexes for common lookups
        {
            QStringLiteral("CREATE INDEX idx_events_ts ON events(ts)"),
            QStringLiteral("CREATE INDEX idx_jobs_product ON jobs(product, id)"),
            QStringLiteral("CREATE INDEX idx_install_log_product ON install_log(product, version)"),
        },
        // v3: fleet reports waiting to be sent (oldest first)
        {
            QStringLiteral(R"(CREATE TABLE report_outbox (
                id INTEGER PRIMARY KEY,
                ts TEXT NOT NULL,
                body TEXT NOT NULL))"),
        },
    };
    return m;
}

} // namespace updraft::migrations
