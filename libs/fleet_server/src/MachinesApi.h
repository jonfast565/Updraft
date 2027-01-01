// +--------------------------------------------------------------------------------------------------+
// | File:        MachinesApi.h                                                                       |
// | Description: The console's view of the machines and what sorts them: who may join, tags and      |
// |              notes, categories, assigned software, the compliance rules and the summary of the   |
// |              fleet.                                                                              |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "AccountsApi.h"
#include "AlertDesk.h"
#include "Assignments.h"
#include "AuditLog.h"
#include "Caller.h"
#include "FleetCare.h"
#include "LiveChannel.h"
#include "MachineRegister.h"
#include "MachineStore.h"
#include "RetentionPolicy.h"
#include "updraft/base/Json.h"
#include "updraft/db/Database.h"
#include "updraft/httpserver/HttpServer.h"
#include "updraft/httpserver/Request.h"

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

// The console's view of the machines and what sorts them: who may join, tags and notes, categories, assigned software,
// the compliance rules and the summary of the fleet. Who may ask was decided at the door (AccountsApi).
class MachinesApi
{
public:
    using Json = updraft::base::Json;
    using ResponderPtr = updraft::http::ResponderPtr;
    using Request = updraft::http::Request;

    struct Around
    {
        updraft::db::Database& db;
        AccountsApi& accounts;
        MachineRegister& enrollments;
        MachineStore& machines;
        FleetCare& care;
        Assignments& assignments;
        AuditLog& audit;
        AlertDesk& alerts;
        LiveChannel& live;
        const RetentionPolicy& retention;
        const ServerApprover& approver;
        std::function<std::uint16_t()> oldPort; // where old systems connect; 0 = nowhere
    };

    explicit MachinesApi(Around around)
        : m_around(std::move(around))
    {}

    bool handle(const ResponderPtr& s, const Request& r, const Caller& caller); // false for a path it does not own
    void followAssignments(); // what changed about the machines may change who gets what

private:
    bool enrollment(const ResponderPtr& s, const Request& r, const Caller& caller);
    bool care(const ResponderPtr& s, const Request& r, const Caller& caller);
    bool assignments(const ResponderPtr& s, const Request& r, const Caller& caller);
    bool sorting(const ResponderPtr& s, const Request& r, const Caller& caller);
    bool fleet(const ResponderPtr& s, const Request& r);
    bool stock(const ResponderPtr& responder, const Request& request,
               const Caller& caller); // machines, rules, compliance
    bool search(const ResponderPtr& s, const Request& r) const;
    bool changeRules(const ResponderPtr& responder, const Request& request); // false: refused, and answered
    Json withLines(const Json& machines) const;
    Json adminView(const Request& r, const Caller& caller, bool* found) const;
    static int staleDays(const std::string& text);

    Around m_around;
};
