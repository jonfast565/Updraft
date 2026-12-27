// +--------------------------------------------------------------------------------------------------+
// | File:        HelpDesk.h                                                                          |
// | Description: People at the machines who asked for help (docs/self-service.md): GET               |
// |              /admin/help[?closed=1] {"requests":[{number, machine, received, state,              |
// |              request:{...}, by?, changed?}], "kept_days"}, the newest first POST                 |
// |              /admin/help/<number> {"state":"taken"|"closed"}                                     |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "AlertDesk.h"
#include "AuditLog.h"
#include "HelpStore.h"

#include "updraft/httpserver/HttpServer.h"
#include "updraft/httpserver/Request.h"

#include <functional>
#include <string>

// People at the machines who asked for help (docs/self-service.md):
//
//   GET  /admin/help[?closed=1]    {"requests":[{number, machine, received, state, request:{...}, by?, changed?}],
//   "kept_days"}, the newest first POST /admin/help/<number>      {"state":"taken"|"closed"}
class HelpDesk
{
public:
    using ResponderPtr = updraft::http::ResponderPtr;
    using Request = updraft::http::Request;

    HelpDesk(updraft::db::Database& db, AuditLog& audit, std::function<void()> changed, int keptDays)
        : m_store(db),
          m_audit(audit),
          m_changed(std::move(changed)),
          m_keptDays(keptDays)
    {}

    bool handle(const ResponderPtr& s, const Request& r, const std::string& who); // false for a path it does not own
    std::vector<AlertDesk::Event> events() const; // for an alert: those nobody took. Without the note

private:
    static updraft::base::Json no(const char* why);

    void change(const ResponderPtr& s, const Request& r, const std::string& who);
    HelpStore m_store;
    AuditLog& m_audit;
    std::function<void()> m_changed;
    int m_keptDays;
};
