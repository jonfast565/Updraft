// +--------------------------------------------------------------------------------------------------+
// | File:        AlertDesk.h                                                                         |
// | Description: Raises an alert when a machine is not heard of any more or fails a rule somebody    |
// |              chose, and tells people about it (docs/alerts.md).                                  |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "AlertMessage.h"
#include "AlertSender.h"
#include "AlertStore.h"
#include "AuditLog.h"
#include "MachineStore.h"

#include "updraft/httpserver/HttpServer.h"
#include "updraft/httpserver/Request.h"

#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <string>
#include <vector>

// Raises an alert when a machine is not heard of any more or fails a rule somebody chose, and tells people about it
// (docs/alerts.md).
//
//   GET  /admin/alerts                 {"alerts":[...], "silences":[...], "on", "quiet", "stuck"}
//   POST /admin/alerts/acknowledge     {"alerts":[<id>, ...]}
//   POST /admin/alerts/silence         {"machine" or "tag", "until"}: raised as ever, but nobody is told; "" ends it
//   GET, PUT /admin/alerts/settings    fleet::AlertSettings, without its secrets; with "reach": how fast silence is
//   noticed POST /admin/alerts/test            {"by":"mail"|"webhook", "settings":{...}}: sends one message with what
//   is in the form
// Who may ask is in accounts::EndpointTable. Everything here happens with the server's lock held but the sending.
//
// What can't be judged neither raises nor ends an alert. What a person changed (an exception, a rule, a machine
// forgotten) ends it without a message. A receiver that doesn't answer is asked again, and gets then what is true by
// then.
class AlertDesk
{
public:
    using Json = updraft::base::Json;
    using TimePoint = updraft::base::TimePoint;
    using ResponderPtr = updraft::http::ResponderPtr;
    using Request = updraft::http::Request;
    using AlertSettings = updraft::fleet::AlertSettings;
    static constexpr std::chrono::minutes kBetween{ 5 }; // two messages to one receiver
    static constexpr int kMissedChecks = 3;
    static constexpr int kUnknownInterval =
        24 * 60; // of a machine that does not say how often it asks: at least once a day
    static constexpr std::size_t kMostListed = 1000;
    static constexpr int kMaxSilentDays = 90;

    // Something that is there or not, and that somebody else knows: a request for help, somebody who administers a
    // machine for a time. It is raised at once, and gone without a message.
    struct Event
    {
        std::string key;
        std::string machine;
        std::string since;
        std::string evidence;
    }; // key: "<kind>:<which>", in place of a rule

    struct Around
    {
        std::function<bool(const std::string& machine)> onLine; // whether its live line stands
        std::function<void()> changed;                          // what consoles show
        AlertSender::Options sender;
        std::function<std::vector<Event>()> events;
    };

    AlertDesk(updraft::db::Database& db, const MachineStore& machines, AuditLog& audit, Around around);
    bool open(TimePoint now); // tables and settings

    bool handle(const ResponderPtr& s, const Request& r, const std::string& who); // false for a path it does not own
    void tick(TimePoint now);                                                     // once a minute
    void heard(const std::string& machine, TimePoint now);                        // it said something

    void lookAgain() { m_all = true; } // rules, exceptions or tags changed

    void forget(const std::string& machine)
    {
        m_heard.erase(machine);
        m_lines.erase(machine);
        m_live.erase(machine);
    }

private:
    using Alert = AlertStore::Alert;
    using Key = std::pair<std::string, std::string>; // rule, machine

    struct Receiver
    {
        explicit Receiver(const char* column)
            : name(column)
        {}

        const char* name; // the column in `alerts`
        bool busy = false;
        TimePoint next{};
        int failures = 0;
        std::string trouble;
        std::vector<Alert> sent; // on its way
    };

    struct Result
    {
        int receiver;
        std::string why;
    };

    void judgeContact(TimePoint now);
    void noteLine(const MachineStore::Contact& contact, TimePoint now);          // whether its live line stands
    std::map<std::string, const MachineStore::Contact*> watchedContacts() const; // by machine, into m_contacts
    void judgeSilence(const MachineStore::Contact& contact, TimePoint now);
    void judgeRules(TimePoint now);
    void takeAskedFindings(TimePoint now);
    void takeFindings(const std::string& only, TimePoint now); // only: one machine, "" = all
    void judgeEvents(TimePoint now);
    std::map<Key, Event> wantedEvents() const;
    static std::string eventTitle(const std::string& rule); // "" = a compliance rule
    bool wanted(const std::string& kind) const;
    void takeFinding(const std::string& machine, const updraft::fleet::Finding& f, TimePoint now);
    void raiseDue(TimePoint now);
    void endAll(const std::function<bool(const Alert&)>& which, TimePoint now);
    void end(const Alert& a, bool tell, TimePoint now);
    int silentMinutes(const MachineStore::Contact& c) const; // so long may it say nothing
    TimePoint lastHeard(const MachineStore::Contact& c) const;
    void takeResults(TimePoint now);
    void tell(int which, TimePoint now);
    std::vector<AlertMessage::Line> lines(const std::vector<Alert>& alerts) const;
    std::set<std::string> silenced(TimePoint now) const; // machines
    std::map<std::string, std::string> titles() const;
    int waitFor(const std::string& rule) const;

    void list(const ResponderPtr& s, const Request& r, const std::string& who);
    void acknowledge(const ResponderPtr& s, const Request& r, const std::string& who);
    void silence(const ResponderPtr& s, const Request& r, const std::string& who);
    void settings(const ResponderPtr& s, const Request& r, const std::string& who);
    void change(const ResponderPtr& s, const Request& r, const std::string& who);
    void test(const ResponderPtr& s, const Request& r, const std::string& who);
    void refuse(const ResponderPtr& s, const Request& r, int status, const std::string& why);
    static void answer(const ResponderPtr& s, Json body = Json(Json::Object{}));
    Json reach() const;

    AlertStore m_store;
    const MachineStore& m_machines;
    AuditLog& m_audit;
    Around m_around;
    AlertSettings m_settings;
    TimePoint m_start{};
    std::map<Key, Alert> m_open;                   // of this tick
    std::vector<MachineStore::Contact> m_contacts; // the same
    // since the server started
    std::map<std::string, TimePoint> m_heard;
    std::map<std::string, TimePoint> m_lines;
    std::set<std::string> m_live;  // machines that use the live channel
    std::set<std::string> m_asked; // machines whose rules are looked at next
    bool m_all = true;
    bool m_news = false;
    TimePoint m_dropped{};
    Receiver m_receivers[2]{ Receiver("mail"), Receiver("webhook") };
    std::mutex m_resultLock;
    std::vector<Result> m_results;
    std::unique_ptr<AlertSender> m_sender; // last: its thread adds results
};
