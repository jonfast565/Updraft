// +--------------------------------------------------------------------------------------------------+
// | File:        MachineSorting.h                                                                    |
// | Description: What the machines are sorted by (fleet::MachineCategories, fleet::SmartGroups).     |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "AuditLog.h"
#include "MayApprove.h"
#include "ServerApprover.h"
#include "updraft/base/Json.h"
#include "updraft/db/Database.h"
#include "updraft/fleet/MachineCategories.h"
#include "updraft/fleet/SmartGroups.h"

#include <cstdint>
#include <map>
#include <set>
#include <string>
#include <vector>

// What the machines are sorted by (fleet::MachineCategories, fleet::SmartGroups).
//
//   GET  /admin/machine-categories          -> {"categories": [...], "revision", "machines": {"role.kiosk": 3},
//   "loose": {"role.test": 1}} PUT  /admin/machine-categories          {"categories": [...], "revision"}: replaces them
//   all, or nothing POST /admin/machine-categories/values   {"machines": [...], "set": {"role": "kiosk", "site":
//   null}}; null: not set GET  /admin/smart-groups                -> {"groups": [...], "revision"}
//   PUT  /admin/smart-groups                {"groups": [...], "revision"}
//
// A category's value decides what a machine is set to and which software it is offered, and the server signs that. So
// only an admin changes them (accounts::Access::Approving), unlike tags, and /admin/tags leaves them alone. `loose` are
// tags that look like a value but are none: whoever makes the category decides whether they are taken over. `revision`
// is that of the list that was changed: somebody else's change is not lost. Used under the server's lock.
class MachineSorting
{
public:
    using Json = updraft::base::Json;
    using TimePoint = updraft::base::TimePoint;
    using Answer = ServerApprover::Answer;

    MachineSorting(updraft::db::Database& db, AuditLog& audit)
        : m_db(db),
          m_audit(audit)
    {}

    static bool createTables(updraft::db::Database& db);
    static updraft::fleet::MachineCategories categories(updraft::db::Database& db);
    static updraft::fleet::SmartGroups groups(updraft::db::Database& db);

    static bool owns(const std::string& path);
    // `known`: the machines the server has heard of. `signs`: whoever asks may cause a signature of the server; without
    // that, a smart group that decides who gets which software stays as it is (Assignments::steering).
    Answer handle(const std::string& method, const std::string& path, const Json& body, const std::string& who,
                  const std::set<std::string>& known, const MayApprove& approves, TimePoint now) const;

private:
    struct Kept
    {
        Json list;
        std::string revision;
    };

    using TagCounts = std::map<std::string, std::int64_t>;

    static MachineSorting::Answer refuse(int status, const std::string& why);
    static std::string machines(int n);

    static Kept kept(updraft::db::Database& db, const std::string& name); // null: nobody changed it yet
    Answer save(const std::string& name, const Json& list, const Json& revision, const std::string& who,
                TimePoint now) const;
    Answer showCategories() const;
    // The tags that a category has as a value go to `counts`, those that only look like one to `loose`.
    static void countTags(const std::vector<std::string>& tags, const updraft::fleet::MachineCategories& all,
                          TagCounts* counts, TagCounts* loose);
    static void countLost(const std::vector<std::string>& values, const updraft::fleet::MachineCategories& next,
                          std::map<std::string, int>* lost); // those that `next` does not have
    Answer changeCategories(const Json& body, const std::string& who, TimePoint now) const;
    Answer setValues(const Json& body, const std::string& who, const std::set<std::string>& known, TimePoint now) const;
    Answer showGroups() const;
    Answer changeGroups(const Json& body, const std::string& who, const MayApprove& approves, TimePoint now) const;
    // Why the categories can't become `next` while machines are as they are, "" = they can.
    std::string inTheWay(const updraft::fleet::MachineCategories& next) const;

    updraft::db::Database& m_db;
    AuditLog& m_audit;
};
