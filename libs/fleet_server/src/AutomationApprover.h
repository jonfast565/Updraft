// +--------------------------------------------------------------------------------------------------+
// | File:        AutomationApprover.h                                                                |
// | Description: Commands that no person approves, for AI clients that an admin's access key lets do |
// |              so (KeyScope::Run).                                                                 |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-02                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "CommandQueue.h"
#include "OwnKey.h"
#include "updraft/certs/EnrolledMachine.h"
#include "updraft/fleet/BuiltCommand.h"
#include "updraft/sealed_script/ScriptSealer.h"

#include <functional>
#include <optional>
#include <string>
#include <vector>

// Commands that no person approves, for AI clients that an admin's access key lets do so (KeyScope::Run). The key is of
// an account of the kind Automation, apart from the server's own (ServerApprover), and approves for no other: named
// machines, few actions, 30 days (docs/central-control.md#automation). Each machine checks all of that again, and
// whether its owner takes such commands at all.
//
//   GET  /admin/automation                    -> {"automation": null | {account, fingerprint, until?, next?, problem,
//   may, machines, stopped?: {by, at}, ...}} POST /admin/automation/run {"command", "reason", "valid_minutes"?}   ->
//   {"id"}      for access keys only GET  /admin/automation/runs/<command>/output?machine=&after=         as
//   /admin/commands/<id>/output, opened here POST /admin/automation/stop               approves nothing from now on,
//   /and what no machine has fetched yet is taken back
//   POST /admin/automation/resume
//   POST /admin/automation/replace {"replace": "<new id>"}               the key was stolen (OwnKey)
//
// Used under the server's lock.
class AutomationApprover
{
public:
    using Json = updraft::base::Json;
    using TimePoint = updraft::base::TimePoint;
    using Options = OwnKey::Options;
    using Answer = OwnKey::Answer;
    static constexpr int kPerHour = 60;
    static constexpr int kMostMachines = 20;
    static constexpr int kUsualMinutes = 15;
    static constexpr int kMostMinutes = 240;
    static constexpr int kMaxReason = 1000;

    struct Around
    {
        std::function<std::optional<Json>(const std::string& machine)> enrolled; // MachineRegister::entry
        std::function<Json(const std::string& machine)>
            listed; // as GET /admin/machines has it, null = it never reported
        std::function<std::string(const std::string& envelope, TimePoint now)>
            send; // the way every command goes; "" or why not
    };

    AutomationApprover(updraft::db::Database& db, FleetTrust& trust, AuditLog& audit, const CommandQueue& queue,
                       Around around)
        : m_db(db),
          m_trust(trust),
          m_audit(audit),
          m_queue(queue),
          m_around(std::move(around)),
          m_key(trust, audit, { "automation-renewed", "automation-replaced" })
    {}

    // "" when these go together with the rest.
    static std::string problem(const Options& o, const Options& approver, const std::string& updates,
                               const std::string& rootFile);
    bool start(const Options& o, const Options& approver, const std::string& updates, TimePoint now, std::string* err);

    bool on() const { return m_key.on(); }

    void tick(TimePoint now);

    std::string waiting() const { return m_key.waiting(); }

    Json state(TimePoint now) const;
    Answer run(const Json& body, const std::string& who, TimePoint now);
    Answer stop(const std::string& who, TimePoint now);
    Answer resume(TimePoint now);
    Answer replace(const std::string& newId, TimePoint now);
    // What a script of its own wrote; nullopt for any other command.
    std::optional<Json> output(const std::string& command, const std::string& machine, std::int64_t after) const;
    // Marks its commands in GET /admin/commands. `names`: with who asked, and why.
    void mark(Json* commands, bool names) const;

private:
    using Command = updraft::fleet::Command;
    using Built = updraft::fleet::BuiltCommand;

    static updraft::fleet::BuiltCommand no(std::string why);

    // A copy: the trust file may be read again, and be another one, with any question to it.
    std::optional<updraft::Account> account() const
    {
        const auto* currentAccount = m_key.account();

        return currentAccount ? std::optional(*currentAccount) : std::nullopt;
    }

    std::optional<bool> stopped() const;     // nullopt: the database does not say
    std::string whyNot(TimePoint now) const; // it approves nothing at all now, "" = it does
    Built make(const Json& wanted, int minutes, TimePoint now) const;
    Built makeJob(const Json& wanted, int minutes, TimePoint now) const;
    static Built makeFiles(const Json& wanted, int minutes, TimePoint now);
    std::string refusal(const Command& c, TimePoint now) const;
    using Readers = std::vector<updraft::sealed_script::ScriptSealer::Machine>;
    std::string doubt(const std::vector<std::string>& machines,
                      Readers* keys) const; // whether these are the machines they seem to be
    std::optional<updraft::certs::EnrolledMachine> machine(const std::string& id) const;
    std::int64_t lastHour(TimePoint now) const;
    Answer refuse(int status, const std::string& why, TimePoint now) const;
    // The steps of run(): whether it approves anything now (nullopt = it does), then the command for machines that are
    // who they seem to be, a script sealed for whoever has to read it, and last its way into the queue.
    std::optional<Answer> closed(TimePoint now) const;
    Built sealed(Command command, const std::string& key, TimePoint now) const;
    Answer send(const Command& command, const std::string& key, const std::string& reason, const std::string& who,
                TimePoint now);

    updraft::db::Database& m_db;
    FleetTrust& m_trust;
    AuditLog& m_audit;
    const CommandQueue& m_queue;
    Around m_around;
    OwnKey m_key;
};
