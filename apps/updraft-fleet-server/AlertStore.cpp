#include "AlertStore.h"

using updraft::base::Json;
using updraft::base::Time;

bool AlertStore::createTables() const
{
    return m_db.execute(
               "CREATE TABLE IF NOT EXISTS alert_settings (id INTEGER PRIMARY KEY, settings TEXT NOT NULL, changed TEXT NOT NULL, changed_by TEXT NOT NULL)") &&
           m_db.execute(R"(CREATE TABLE IF NOT EXISTS alerts (
               id $ID, rule TEXT NOT NULL, machine TEXT NOT NULL, since TEXT NOT NULL, raised TEXT NOT NULL, evidence TEXT NOT NULL, failing INTEGER NOT NULL,
               acknowledged TEXT NOT NULL, acknowledged_by TEXT NOT NULL, ended TEXT NOT NULL, mail INTEGER NOT NULL, webhook INTEGER NOT NULL))") &&
           m_db.execute("CREATE INDEX IF NOT EXISTS idx_alerts_ended ON alerts(ended)") &&
           m_db.execute(
               "CREATE TABLE IF NOT EXISTS alert_silences (machine TEXT NOT NULL, tag TEXT NOT NULL, until TEXT NOT NULL, made_by TEXT NOT NULL, PRIMARY KEY (machine, tag))") &&
           m_db.execute("CREATE TABLE IF NOT EXISTS machine_lines (machine TEXT PRIMARY KEY)");
}

AlertStore::AlertSettings AlertStore::settings() const
{
    const auto row = m_db.queryRow("SELECT settings FROM alert_settings WHERE id = 1");
    const auto parsed = row ? Json::parse(row->text(0)) : std::nullopt;
    std::string why;

    return parsed ? AlertSettings::read(*parsed, &why).value_or(AlertSettings{}) : AlertSettings{};
}

bool AlertStore::save(const AlertSettings& s, const std::string& by, TimePoint now) const
{
    return m_db.execute(
        "INSERT INTO alert_settings(id, settings, changed, changed_by) VALUES (1,?,?,?) ON CONFLICT(id) DO UPDATE SET settings = excluded.settings, changed = excluded.changed, changed_by = excluded.changed_by",
        { s.toJson(true).dump(), Time::toIso(now), by });
}

std::vector<AlertStore::Alert> AlertStore::read(const std::string& where) const
{
    std::vector<Alert> out;

    const auto rows = m_db.query(
        "SELECT id, rule, machine, since, raised, evidence, failing, acknowledged, acknowledged_by, ended, mail, webhook FROM alerts WHERE " +
        where + " ORDER BY id");
    for (const updraft::db::Row& q : rows ? *rows : updraft::db::Rows{})
    {
        Alert alert;
        alert.id = q.integer(0);
        alert.rule = q.text(1);
        alert.machine = q.text(2);
        alert.since = q.text(3);
        alert.raised = q.text(4);
        alert.evidence = q.text(5);
        alert.failing = q.integer(6) != 0;
        alert.acknowledged = q.text(7);
        alert.acknowledgedBy = q.text(8);
        alert.ended = q.text(9);
        alert.mail = Told(q.integer(10));
        alert.webhook = Told(q.integer(11));

        out.push_back(std::move(alert));
    }

    return out;
}

std::vector<AlertStore::Alert> AlertStore::open() const
{
    return read("ended = ''");
}

std::vector<AlertStore::Alert> AlertStore::untold(const char* receiver) const
{
    const std::string text = receiver;

    return read("(ended = '' AND raised <> '' AND " + text + " = 0) OR (ended <> '' AND " + text + " < 2)");
}

bool AlertStore::add(const Alert& a) const
{
    const auto row = m_db.queryRow("SELECT COUNT(*) FROM alerts WHERE ended = ''");
    if (row && row->integer(0) >= kMaxOpen)
    {
        return false;
    }

    return m_db
        .insert(
            "INSERT INTO alerts(rule, machine, since, raised, evidence, failing, acknowledged, acknowledged_by, ended, mail, webhook) VALUES (?,?,?,?,?,?,'','','',0,0)",
            { a.rule, a.machine, a.since, a.raised, a.evidence, std::int64_t(a.failing) })
        .has_value();
}

void AlertStore::judged(std::int64_t id, bool failing, const std::string& evidence) const
{
    m_db.execute("UPDATE alerts SET failing = ?, evidence = ? WHERE id = ?", { std::int64_t(failing), evidence, id });
}

void AlertStore::raise(std::int64_t id, TimePoint now) const
{
    m_db.execute("UPDATE alerts SET raised = ? WHERE id = ?", { Time::toIso(now), id });
}

void AlertStore::end(std::int64_t id, bool tell, TimePoint now) const
{
    m_db.execute("DELETE FROM alerts WHERE id = ? AND raised = ''", { id });
    m_db.execute(std::string("UPDATE alerts SET ended = ?") + (tell ? "" : ", mail = 2, webhook = 2") + " WHERE id = ?",
                 { Time::toIso(now), id });
}

// One that ended while its message was on the way is told again, as ended.
void AlertStore::told(const char* receiver, const std::vector<Alert>& alerts) const
{
    for (const Alert& a : alerts)
    {
        m_db.execute(std::string("UPDATE alerts SET ") + receiver + " = ? WHERE id = ? AND " + receiver + " < 2",
                     { std::int64_t(a.ended.empty() ? Told::Raised : Told::Ended), a.id });
    }
}

void AlertStore::pass(const char* receiver) const
{
    m_db.execute(std::string("UPDATE alerts SET ") + receiver + " = 2 WHERE ended <> '' AND " + receiver + " < 2");
}

bool AlertStore::acknowledge(std::int64_t id, const std::string& by, TimePoint now) const
{
    m_db.execute("UPDATE alerts SET acknowledged = ?, acknowledged_by = ? WHERE id = ? AND ended = '' AND raised <> ''",
                 { Time::toIso(now), by, id });
    return m_db.changes() > 0;
}

void AlertStore::drop(TimePoint now) const
{
    m_db.execute("DELETE FROM alerts WHERE ended <> '' AND ended < ?",
                 { Time::toIso(now - std::chrono::days(kKeptDays)) });
    m_db.execute("DELETE FROM alert_silences WHERE until < ?", { Time::toIso(now) });
}

std::vector<AlertStore::Silence> AlertStore::silences(TimePoint now) const
{
    std::vector<Silence> out;

    const auto rows =
        m_db.query("SELECT machine, tag, until, made_by FROM alert_silences WHERE until > ? ORDER BY machine, tag",
                   { Time::toIso(now) });
    for (const updraft::db::Row& q : rows ? *rows : updraft::db::Rows{})
    {
        out.push_back({ q.text(0), q.text(1), q.text(2), q.text(3) });
    }

    return out;
}

bool AlertStore::silence(const Silence& s) const
{
    if (s.until.empty())
    {
        return m_db.execute("DELETE FROM alert_silences WHERE machine = ? AND tag = ?", { s.machine, s.tag });
    }

    return m_db.execute(
        "INSERT INTO alert_silences(machine, tag, until, made_by) VALUES (?,?,?,?) ON CONFLICT(machine, tag) DO UPDATE SET until = excluded.until, made_by = excluded.made_by",
        { s.machine, s.tag, s.until, s.by });
}

std::set<std::string> AlertStore::onLine() const
{
    std::set<std::string> out;

    const auto rows = m_db.query("SELECT machine FROM machine_lines");
    for (const updraft::db::Row& q : rows ? *rows : updraft::db::Rows{})
    {
        out.insert(q.text(0));
    }

    return out;
}

void AlertStore::setOnLine(const std::string& machine, bool on) const
{
    if (on)
    {
        m_db.execute("INSERT INTO machine_lines(machine) VALUES (?) ON CONFLICT(machine) DO NOTHING", { machine });
    }
    else
    {
        m_db.execute("DELETE FROM machine_lines WHERE machine = ?", { machine });
    }
}
