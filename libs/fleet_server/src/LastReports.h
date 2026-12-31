// +--------------------------------------------------------------------------------------------------+
// | File:        LastReports.h                                                                       |
// | Description: The last report of one kind from each machine, in a table of its own (machine,      |
// |              received, report).                                                                  |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "FleetFields.h"
#include "updraft/base/Json.h"
#include "updraft/db/Database.h"

#include <map>
#include <optional>
#include <string>
#include <utility>

// The last report of one kind from each machine, in a table of its own (machine, received, report). The class for each
// kind makes its table, so that the text of every table stands in the sources as it is.
template <class Report>
class LastReports
{
public:
    virtual ~LastReports() = default;

    // Whether it was valid. Without a report the machine doesn't send them any more, and what was known goes.
    bool store(const updraft::base::Json& entry, const std::string& now) const
    {
        const std::string& machine = entry["machine"].asString();

        if (!FleetFields::machineId(machine))
        {
            return false;
        }

        if (entry["report"].isNull())
        {
            return m_db.execute("DELETE FROM " + m_table + " WHERE machine = ?", { machine });
        }

        auto report = Report::read(entry["report"]);

        if (!report)
        {
            return false;
        }

        trim(&*report);
        return m_db.execute("INSERT INTO " + m_table +
                                "(machine, received, report) VALUES (?,?,?) ON CONFLICT(machine) DO UPDATE SET "
                                "received = excluded.received, report = excluded.report",
                            { machine, now, report->toJson().dump() });
    }

    std::map<std::string, Report> all(const std::string& only = {}) const // by machine
    {
        std::map<std::string, Report> out;

        const std::string select = "SELECT machine, report FROM " + m_table;
        const auto rows = only.empty() ? m_db.query(select) : m_db.query(select + " WHERE machine = ?", { only });
        for (const updraft::db::Row& row : rows ? *rows : updraft::db::Rows{})
        {
            const auto parsed = updraft::base::Json::parse(row.text(1));
            auto report = parsed ? Report::read(*parsed) : std::nullopt;
            if (report)
            {
                out.emplace(row.text(0), std::move(*report));
            }
        }

        return out;
    }

protected:
    LastReports(updraft::db::Database& db, std::string table)
        : m_db(db),
          m_table(std::move(table))
    {}

    virtual void trim(Report*) const {} // what isn't kept here

    updraft::db::Database& m_db;

private:
    std::string m_table;
};
