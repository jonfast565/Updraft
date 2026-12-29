#include "FollowedReleases.h"

using updraft::base::Time;

bool FollowedReleases::createTables() const
{
    return m_db.execute(R"(CREATE TABLE IF NOT EXISTS followed_releases (
               package TEXT NOT NULL, repo TEXT NOT NULL, tag TEXT NOT NULL, release_id INTEGER NOT NULL, published TEXT NOT NULL,
               version TEXT NOT NULL, folder TEXT NOT NULL, state INTEGER NOT NULL, why TEXT NOT NULL, seen TEXT NOT NULL,
               changed TEXT NOT NULL, PRIMARY KEY (package, repo, tag)))") &&
           m_db.execute(
               "CREATE TABLE IF NOT EXISTS release_source (id INTEGER PRIMARY KEY, token TEXT NOT NULL, changed TEXT NOT NULL, changed_by TEXT NOT NULL)");
}

std::vector<FollowedReleases::Entry> FollowedReleases::of(const std::string& package, const std::string& repo) const
{
    std::vector<Entry> out;

    const auto rows = m_db.query(
        "SELECT tag, release_id, published, version, folder, state, why, seen FROM followed_releases WHERE package = ? AND repo = ? ORDER BY published, release_id",
        { package, repo });
    for (const updraft::db::Row& row : rows ? *rows : updraft::db::Rows{})
    {
        Entry entry;
        entry.package = package;
        entry.repo = repo;
        entry.tag = row.text(0);
        entry.id = row.integer(1);
        entry.published = row.text(2);
        entry.version = row.text(3);
        entry.folder = row.text(4);
        entry.state = State(row.integer(5));
        entry.why = row.text(6);
        entry.seen = row.text(7);

        out.push_back(std::move(entry));
    }

    return out;
}

bool FollowedReleases::keep(const Entry& e, updraft::base::TimePoint now) const
{
    return m_db.execute(
        "INSERT INTO followed_releases(package, repo, tag, release_id, published, version, folder, state, why, seen, changed) VALUES (?,?,?,?,?,?,?,?,?,?,?) "
        "ON CONFLICT(package, repo, tag) DO UPDATE SET release_id = excluded.release_id, published = excluded.published, version = excluded.version, "
        "folder = excluded.folder, state = excluded.state, why = excluded.why, seen = excluded.seen, changed = excluded.changed",
        {
            e.package, e.repo, e.tag, e.id, e.published, e.version, e.folder, std::int64_t(e.state), e.why, e.seen,
            Time::toIso(now)
        });
}

void FollowedReleases::removed(const std::string& package, const std::string& folder) const
{
    m_db.execute("UPDATE followed_releases SET state = ? WHERE package = ? AND folder = ? AND state = ?",
                 { std::int64_t(State::Removed), package, folder, std::int64_t(State::Taken) });
}

std::string FollowedReleases::token() const
{
    const auto row = m_db.queryRow("SELECT token FROM release_source WHERE id = 1");

    return row ? row->text(0) : std::string();
}

bool FollowedReleases::setToken(const std::string& token, const std::string& by, updraft::base::TimePoint now) const
{
    return m_db.execute(
        "INSERT INTO release_source(id, token, changed, changed_by) VALUES (1,?,?,?) ON CONFLICT(id) DO UPDATE SET token = excluded.token, changed = excluded.changed, changed_by = excluded.changed_by",
        { token, Time::toIso(now), by });
}

const char* FollowedReleases::name(State s)
{
    switch (s)
    {
    case State::Refused:
        return "refused";
    case State::Taken:
        return "taken";
    case State::Removed:
        return "removed";
    case State::Waiting:
        break;
    }

    return "waiting";
}
