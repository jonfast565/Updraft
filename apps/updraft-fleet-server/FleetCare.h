// +--------------------------------------------------------------------------------------------------+
// | File:        FleetCare.h                                                                         |
// | Description: The part of the console API that looks after machines, as opposed to what they      |
// |              report: PUT /admin/machines/<id>/about {"tags"?:[...], "note"?:"..."}: replaces     |
// |              what is given POST /admin/tags {"machines":[...], "add"?:[...], "remove"?:[...]}:   |
// |              all of them or none DELETE /admin/machines/<id>: forgets a machine that is offline  |
// |              (ForgottenMachines) GET /admin/software-requests: what people at machines asked for |
// |              (SoftwareStore::requests) GET /admin/wake?machines=<id>,<id>: how to wake them, and |
// |              who can (WakeStore::plan) GET /admin/compliance/history?rule=<id>: counts by day,   |
// |              without a rule for all of them together GET                                         |
// |              /admin/changes?machine=<id>&before=<number>&limit=<n>: what changed, newest first,  |
// |              without a machine for all (MachineChanges) GET /admin/exceptions; PUT and DELETE    |
// |              /admin/exceptions/<rule>/<machine> {"reason", "until"}: fleet::RuleException Who    |
// |              may ask is in accounts::EndpointTable.                                              |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "AuditLog.h"
#include "MachineAbout.h"
#include "MachineStore.h"
#include "MayApprove.h"

#include "updraft/httpserver/HttpServer.h"
#include "updraft/httpserver/Request.h"

#include <functional>
#include <initializer_list>
#include <optional>
#include <string>
#include <vector>

// The part of the console API that looks after machines, as opposed to what they report:
//   PUT  /admin/machines/<id>/about   {"tags"?:[...], "note"?:"..."}: replaces what is given
//   POST /admin/tags                  {"machines":[...], "add"?:[...], "remove"?:[...]}: all of them or none
//   DELETE /admin/machines/<id>: forgets a machine that is offline (ForgottenMachines)
//   GET  /admin/software-requests: what people at machines asked for (SoftwareStore::requests)
//   GET  /admin/wake?machines=<id>,<id>: how to wake them, and who can (WakeStore::plan)
//   GET  /admin/compliance/history?rule=<id>: counts by day, without a rule for all of them together
//   GET  /admin/changes?machine=<id>&before=<number>&limit=<n>: what changed, newest first, without a machine for all
//   (MachineChanges) GET  /admin/exceptions; PUT and DELETE /admin/exceptions/<rule>/<machine>  {"reason", "until"}:
//   fleet::RuleException
// Who may ask is in accounts::EndpointTable. Called with the server's lock held.
class FleetCare
{
public:
    using Json = updraft::base::Json;
    using ResponderPtr = updraft::http::ResponderPtr;
    using Request = updraft::http::Request;
    using Changed = std::function<void(std::initializer_list<std::string>)>; // topics of the live channel

    FleetCare(updraft::db::Database& db, const MachineStore& machines, AuditLog& audit, Changed changed,
              int changesDays = 0)
        : m_db(db),
          m_machines(machines),
          m_audit(audit),
          m_changed(std::move(changed)),
          m_changesDays(changesDays)
    {}

    // Who asks. `signs`: they may cause a signature of the server, so they may change the tags that decide who gets
    // which software (Assignments).
    struct By
    {
        std::string name;
        MayApprove approves;
    };

    // False for a path it does not own.
    bool handle(const ResponderPtr& s, const Request& r, const By& who) const;
    void
    tick(updraft::base::TimePoint now); // once a minute: exceptions whose time is up, and now and then the day's counts
    // Writes down which of `before` a change of the rules ended.
    void noteEnded(const ExceptionStore::Map& before, updraft::base::TimePoint now) const;

private:
    void about(const ResponderPtr& s, const Request& r, const By& who) const;
    void tags(const ResponderPtr& s, const Request& r, const By& who) const;
    void forget(const ResponderPtr& s, const Request& r, const By& who) const;
    bool steered(const std::string& machine) const; // its tags decide which settings or software it gets
    void softwareRequests(const ResponderPtr& s, const Request& r, const By& who) const;
    void wake(const ResponderPtr& s, const Request& r, const By& who) const;
    void history(const ResponderPtr& s, const Request& r, const By& who) const;
    void changes(const ResponderPtr& s, const Request& r, const By& who) const;
    void exceptions(const ResponderPtr& s, const Request& r, const By& who) const;
    void except(const ResponderPtr& s, const Request& r, const By& who) const;
    void endException(const ResponderPtr& s, const Request& r, const By& who) const;
    void ended(const updraft::fleet::RuleException& e, const std::string& why, updraft::base::TimePoint now) const;
    void changeAbout(const ResponderPtr& responder, const Request& request, const std::vector<std::string>& machines,
                     const Json& body, const By& who) const;
    // A tag of the change that decides which software machines get, so that only some may set it.
    std::optional<std::string> steeringTag(const std::vector<std::string>& machines,
                                           const MachineAbout::Change& change) const;
    static std::string machineIn(const std::string& path); // the <id> of /admin/machines/<id>...
    void refuse(const ResponderPtr& s, const Request& r, int status, const std::string& why,
                Json extra = Json(Json::Object{})) const;
    static void answer(const ResponderPtr& s, Json body = Json(Json::Object{}));

    updraft::db::Database& m_db;
    const MachineStore& m_machines;
    AuditLog& m_audit;
    Changed m_changed;
    int m_changesDays;                    // how long changes are kept; 0 = for good
    updraft::base::TimePoint m_counted{}; // when the day's counts were last kept
};
