#include "TrustWatch.h"

#include "updraft/base/Json.h"
#include "updraft/base/Time.h"
#include "updraft/model/Trust.h"

using updraft::Trust;
using updraft::TrustFile;
using updraft::base::Json;
using updraft::base::Time;
using updraft::base::TimePoint;

bool TrustWatch::createTables(updraft::db::Database& db)
{
    return db.execute("CREATE TABLE IF NOT EXISTS trust_published (serial BIGINT PRIMARY KEY, seen TEXT NOT NULL)");
}

void TrustWatch::look(TimePoint now)
{
    const Json trustAfter = m_updates.on() ? m_updates.trustAfter(m_seen) : Json();

    if (trustAfter.isNull())
    {
        return;
    }

    m_seen = Trust::seenAs(trustAfter["file"].asString(), trustAfter["signature"].asString(),
                           trustAfter["roots"].asString());

    const auto file = TrustFile::parse(trustAfter["file"].asString(), nullptr);

    m_serial = file ? file->serial : -1;

    if (!file)
    {
        return;
    }

    m_db.execute("INSERT INTO trust_published(serial, seen) VALUES (?,?) ON CONFLICT(serial) DO NOTHING",
                 { m_serial, Time::toIso(now) });

    const auto row = m_db.query("SELECT seen FROM trust_published WHERE serial = ?", { m_serial });

    m_since = row && !row->empty() ? row->front().text(0) : Time::toIso(now);
}

std::vector<AlertDesk::Event> TrustWatch::events(TimePoint now)
{
    look(now);

    std::vector<AlertDesk::Event> out;

    if (m_serial < 0)
    {
        return out;
    }

    const TimePoint due = Time::parseIso(m_since).value_or(now) + kGrace;
    const auto rows = m_db.query("SELECT machine, received, keys FROM machine_trust");
    for (const auto& q : rows.value_or(updraft::db::Rows{}))
    {
        const Json parsed = Json::parse(q.text(2)).value_or(Json());
        const auto has = parsed["serial"].integer();
        const std::string& problem = parsed["problem"].asString();
        const bool late = has && *has < m_serial && Time::parseIso(q.text(1)).value_or(TimePoint{}) > due;
        if (!problem.empty())
        {
            out.push_back(
            {
                "trust:" + problem, q.text(0), q.text(1),
                problem == "refused" ? "it refuses a newer one than " + std::to_string(has.value_or(0))
                                     : "its trust file is damaged"
            });
        }
        else if (late)
        {
            out.push_back(
            {
                "trust:behind", q.text(0), m_since,
                "it has " + std::to_string(*has) + ", and " + std::to_string(m_serial) + " is published"
            });
        }
    }

    return out;
}
