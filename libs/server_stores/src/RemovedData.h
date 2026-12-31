// +--------------------------------------------------------------------------------------------------+
// | File:        RemovedData.h                                                                       |
// | Description: What the sweep took away, so an answer can say "removed after 30 days" instead of   |
// |              "unknown" or an empty log.                                                          |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "RetentionPolicy.h"
#include "updraft/base/Json.h"
#include "updraft/db/Database.h"
#include "updraft/fleet/Removed.h"

#include <optional>
#include <string>

// What the sweep took away, so an answer can say "removed after 30 days" instead of "unknown" or an empty log. One
// small row per log, command or install; the row says when and why, never what was in it.
class RemovedData
{
public:
    using Json = updraft::base::Json;
    enum class Kind
    {
        Output,
        Command,
        Install
    }; // Output: a command's or install's text; Install: the install log itself

    RemovedData(updraft::db::Database& db, RetentionPolicy policy)
        : m_db(db),
          m_policy(policy)
    {}

    bool createTables(std::string* err) const;
    bool mark(Kind kind, const std::string& id, const std::string& machine, const updraft::fleet::Removed& why,
              const std::string& lastActive) const;
    std::optional<updraft::fleet::Removed> find(Kind kind, const std::string& id, const std::string& machine) const;
    static const char* kindName(Kind k);
    // The report entries that are still about something: late results, chunks and install logs of what was removed are
    // left out, so they neither come back nor start over. *dropped says how many; the agent is told they arrived.
    Json withoutLate(const Json& reports, int* dropped) const;

    // The admin API's answers, completed: "output_removed" on each job, machine or install whose text is gone,
    // "removed" on a page of output, and "kept_days" where a list only goes back that far.
    void annotateJobs(Json* answer) const;                                 // GET /admin/jobs
    void annotateMachines(const std::string& command, Json* answer) const; // GET /admin/commands/<id>/machines
    void annotateInstalls(const std::string& machine, Json* answer) const; // GET /admin/machines/<id>/installs
    void annotateOutput(const std::string& id, const std::string& machine, Json* answer) const;
    // What GET /admin/commands/<id>/... or .../installs/<log>/output says about something removed; nullopt = never
    // known.
    std::optional<Json> commandAnswer(const std::string& id) const;
    std::optional<Json> installAnswer(const std::string& machine, const std::string& log) const;

private:
    template <typename KeyOf>
    void annotateList(Json* answer, const char* list, KeyOf keyOf) const;
    bool late(const Json& entry) const;
    static Json emptyAnswer(const updraft::fleet::Removed& why);

    updraft::db::Database& m_db;
    RetentionPolicy m_policy;
};
