// +--------------------------------------------------------------------------------------------------+
// | File:        Assignments.h                                                                       |
// | Description: Which software of the catalogue is put on which machines, and what became of the    |
// |              requests of people there.                                                           |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "AuditLog.h"
#include "MachineStore.h"
#include "ServerApprover.h"
#include "updraft/base/Json.h"
#include "updraft/db/Database.h"
#include "updraft/fleet/MachineSelector.h"
#include "updraft/fleet/SmartGroups.h"
#include "updraft/model/Catalog.h"

#include <map>
#include <optional>
#include <set>
#include <string>
#include <vector>

// Which software of the catalogue is put on which machines, and what became of the requests of people there.
//
//   GET    /admin/assignments                  -> {"assignments": [{id, packages, collection?, target, standing,
//   required, by, at, machines, has, missing,
//                                                 unknown, asks?}], "declined": n}     asks: so many machines newly
//                                                 match that somebody has to say yes
//   POST   /admin/assignments/preview          {"target"} -> {"machines": ["<id>"], "undetermined": n}
//   POST   /admin/assignments                  {"packages": [...] | "collection": "<id>", "target", "standing",
//   "required", "reach"} -> {"id"}
//                                              reach: how many machines the person was told; more than that is refused
//                                              (409)
//   GET    /admin/assignments/<id>             -> as above, and "rows": [{machine, package, state: has | missing |
//   unknown, why}] POST   /admin/assignments/<id>/confirm     {"reach"}: yes, those too
//   POST   /admin/assignments/<id>/retry       what gave up tries again
//   DELETE /admin/assignments/<id>             it ends: what is installed stays
//   POST   /admin/software-requests/<id>       {"approve": true | false}
//
// An assignment is sent once to the machines that match now, or stands: then machines that match later get it too, and
// it can be required. The machine hears of it in the part `software` of its signed settings (AssignedSoftware,
// SettingsDesk); no command is signed for it. So only an admin makes one (accounts::Access::Approving), and what
// decides about a standing one (tags, smart groups) is theirs as well (steering()). Used under the server's lock.
class Assignments
{
public:
    using Json = updraft::base::Json;
    using TimePoint = updraft::base::TimePoint;
    using Answer = ServerApprover::Answer;
    static constexpr std::size_t kMax = 500;
    static constexpr std::size_t kMostRows = 2000;
    static constexpr std::size_t kFewMachines =
        3; // a standing one takes in so many a day without asking, or a fifth of the fleet
    static constexpr int kKeptDays =
        30; // one that was sent once is listed for so long, and an answer to a request is told

    Assignments(updraft::db::Database& db, const MachineStore& machines, AuditLog& audit, std::string updates)
        : m_db(db),
          m_machines(machines),
          m_audit(audit),
          m_updates(std::move(updates))
    {}

    static bool createTables(updraft::db::Database& db);

    static bool owns(const std::string& path);
    Answer handle(const std::string& method, const std::string& path, const Json& body, const std::string& who,
                  TimePoint now) const;
    // Machines that newly match, packages that a collection gained, requests that are settled. True: something changed.
    bool tick(TimePoint now) const;

    // By machine: {"assigned": {...}, "declined": [...]}, as the part `software` has it.
    static std::map<std::string, Json> all(updraft::db::Database& db,
                                           const std::string& only = {}); // only: one machine

    struct Steering
    {
        std::set<std::string> tags;
        std::set<std::string> smart;
    };

    static Steering steering(updraft::db::Database& db, const updraft::fleet::SmartGroups& groups);
    static std::string steeringRefusal(const std::string& what);

private:
    using Selector = updraft::fleet::MachineSelector;

    struct One
    {
        std::int64_t id = 0;
        std::string collection;
        std::vector<std::string> packages;
        Selector target;
        bool standing = false;
        bool required = false;
        std::string by;
        std::string at;
        std::int64_t asks = 0;
    };

    struct Row
    {
        std::string machine;
        std::string since;
        std::int64_t number = 0;
        bool automatic = false;
        bool done = false;
    };

    // as the machines reported last
    struct Fleet
    {
        std::vector<Selector::Subject> machines;
        std::map<std::string, Json> reports; // by machine: the entry of MachineStore::machines()
    };

    struct State
    {
        const char* name;
        std::string why;
    }; // has, missing, unknown

    // of the machines of an assignment, by the worst state of its packages there
    struct Counts
    {
        std::int64_t has = 0;
        std::int64_t missing = 0;
        std::int64_t unknown = 0;
    };

    struct Reach
    {
        std::vector<std::string> yes;
        std::set<std::string> no;
        std::int64_t unknown = 0;
    };

    static Assignments::Answer refuse(int status, const std::string& why);
    static updraft::base::Json words(const std::vector<std::string>& all);
    static std::vector<std::string> strings(const updraft::base::Json& list);
    static std::vector<std::string> strings(const std::string& text);

    static std::vector<One> load(updraft::db::Database& db);
    std::optional<One> find(std::int64_t id) const;
    std::vector<Row> rows(std::int64_t id) const;
    Fleet fleet(TimePoint now) const;
    std::optional<updraft::Catalog> catalogue() const;
    Reach reach(const Selector& s, const Fleet& f) const;
    static State stateOf(const std::string& package, const Json& report, const Row& r);
    bool give(std::int64_t id, const std::vector<std::string>& machines, bool automatic, TimePoint now) const;
    std::int64_t nextNumber(TimePoint now) const;
    Json describe(const One& assignment, const Fleet& snapshot, bool withRows) const;
    // One machine of it. `report`: null when there is none; `list`: null, or gets a line for each package.
    static void count(const One& assignment, const Row& row, const Json* report, Counts* counts, Json* list);
    std::string selectorProblem(const Selector& selector) const;
    // Sets the packages, of its collection or those that were named; "" or why they can't be assigned.
    static std::string choosePackages(const updraft::Catalog& catalog, const Json& packages, One* assignment);
    Answer add(const One& assignment, const std::vector<std::string>& reached, const std::string& who,
               TimePoint now) const;

    Answer list(TimePoint now) const;
    Answer preview(const Json& body, TimePoint now) const;
    Answer create(const Json& body, const std::string& who, TimePoint now) const;
    Answer one(std::int64_t id, TimePoint now) const;
    Answer confirm(std::int64_t id, const Json& body, TimePoint now) const;
    Answer retry(std::int64_t id, TimePoint now) const;
    Answer end(std::int64_t id, TimePoint now) const;
    Answer answerRequest(std::int64_t id, const Json& body, const std::string& who, TimePoint now) const;

    bool follow(const One& a, const Fleet& f, TimePoint now) const; // a standing one
    bool settle(const One& a, const Fleet& f) const;                // one that was sent once
    bool refreshPackages(const One& a, const updraft::Catalog& c) const;
    bool forgetSettled(const Fleet& f, TimePoint now) const; // requests of what is installed, and old answers

    updraft::db::Database& m_db;
    const MachineStore& m_machines;
    AuditLog& m_audit;
    std::string m_updates;
};
