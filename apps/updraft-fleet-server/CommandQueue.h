// +--------------------------------------------------------------------------------------------------+
// | File:        CommandQueue.h                                                                      |
// | Description: The server's side of signed commands.                                               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"
#include "updraft/base/Time.h"
#include "updraft/db/Database.h"
#include "updraft/fleet/Command.h"
#include "updraft/fleet/CommandEnvelope.h"
#include "updraft/fleet/SerialsJson.h"

#include <cstdint>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

// The server's side of signed commands. It cannot sign them. It checks that an envelope is well formed, still valid and
// addressed to someone, so it can route it; agents verify the signatures themselves.
//
//   POST /admin/commands   a CommandSigner envelope   -> {"ok":true,"id":...}
//   GET  /admin/commands                              -> {"commands":[{id, serial, action, product, version, expires,
//                                                         applied, refused, failed, running, open}]}   open: took it,
//                                                         more to come
//                                                     one with times of its own also has schedule, runs_until, active
//                                                     and holding: how many machines still hold it (ScheduleList)
//   POST /v1/report  {"reports":[...], "machine":hex, "host_groups":[...], "after":{account:N},
//   "after_cosigned":{account:N}, "refused"?:[sha256, ...]}
//                                                     -> {"commands":[envelope, ...]}  (serial > after of its account,
//                                                     not expired, addressed to it) commands two people signed
//                                                     (PendingCommands.h) count their serials apart; refused names
//                                                     envelopes it will not take
//   GET  /admin/commands/<id>/machines                -> {"machines":[{machine, outcome, code, final, exit_code,
//   checks, started, ...}],
//                                                         action, subject, version, sent, expires, expired, targets}
//                                                         "automatic": true here and with output: no person signed it
//                                                         (AutomationApprover.h opens the output)
//   GET  /admin/commands/<id>/output?machine=hex&after=N
//                                                     -> {"chunks":[{seq, stream, data}], "next":N, "final":bool}
//   a {"type":"command_result", machine, command, outcome: applied|refused|failed, code?} report entry feeds the
//   counts; a run-script's final result adds final, exit_code, timed_out, bytes, truncated and checks.
//   signers (at most 4 key fingerprints) says whose signatures the agent verified, or for a refusal which keys the
//   envelope names; a result may name its command by payload_sha256 when the agent would not read the payload.
//   a fetch command keeps its file name in the product column; the list shows it as "file".
//   a netboot command keeps its host names there ("web01, web02"); the list shows them as "hosts".
//   a {"type":"command_output", machine, command, seq, stream: out|err|file, data} entry is one chunk of a script's
//   output, or of an install log (command is then the log id).
//   a {"type":"install_log", machine, log, product, version, kind, state:
//   running|succeeded|failed|rolledback|held|handed-off} entry starts or ends an install log (report.install_logs). A
//   job a fleet command started uses the command's id as its log. GET  /admin/machines/<id>/installs                ->
//   {"installs":[{log, product, version, kind, state, started, updated, ...}]} GET
//   /admin/machines/<id>/installs/<log>/output?after=N   -> as the command output above GET  /admin/jobs[?machine=hex]
//   /                  -> {"jobs":[{command, machine, action, subject, version, interpreter?, sent, updated, outcome,
//                                                         code, final, exit_code?, checks?, output_bytes, install?}]}
//                                                         newest first, at most 200; what the agents reported for every
//                                                         signed command except check-now/pause/resume
//   GET  /admin/commands/<id>/script                  -> {"command", "action", "sent", "source":"server",
//   "verified":false,
//                                                         "script":{interpreter, body, args, timeout_sec, checks[]} |
//                                                         null, "body_sha256"} the body of the stored envelope: the
//                                                         server's copy, which the reader checks
//   GET  /admin/commands/<id>/runs[?machine=hex]      -> {"name", "schedule", "runs_until", "runs":[{command, machine,
//   outcome, code, exit_code?, checks?, ...}]}
//                                                         of a script with times of its own: each run reports under an
//                                                         id of its own,
//                                                         "<id>.<slot>", which output and script take too; jobs names
//                                                         its "task"
//   GET  /admin/commands/<id>/envelope                -> {"command", "envelope": as it was signed}: for signing it
//   again; the reader checks it
class CommandQueue
{
public:
    static constexpr int kMaxPerDelivery = 20;
    static constexpr int kMaxStored =
        500; // that people signed, and as many that automation did: neither takes the room of the other

    explicit CommandQueue(updraft::db::Database& db)
        : m_db(db)
    {}

    bool createTables(std::string* err) const;
    // Empty on success (and *id set), otherwise the reason.
    std::string enqueue(std::string_view envelope, updraft::base::TimePoint now, std::string* id) const;
    // The steps enqueue and PendingCommands share: room for one more, an id or serial in use, and a complete envelope
    // into the queue (empty on success, otherwise the reason).
    bool automatic(const std::string& id) const; // no person signed it
    bool acceptsMore(bool automatic = false) const;
    bool taken(const updraft::fleet::Command& c) const;
    std::int64_t lastSerial(const std::string& account,
                            std::int64_t ceiling) const; // the highest that one signature used, 0 = none
    std::string store(const updraft::fleet::CommandEnvelope& envelope, updraft::base::TimePoint now) const;

    // What an agent says it has already taken or refused, from its report.
    struct Seen
    {
        // the highest serial it accepted of each account; apart for two signatures
        updraft::fleet::Serials after;
        updraft::fleet::Serials afterByTwo;
        std::set<std::string> refused; // SHA-256 of envelopes it has refused
        static Seen of(const updraft::base::Json& report);

    private:
        static updraft::fleet::Serials serials(const updraft::base::Json& accounts); // no more than a fleet can have
    };

    // A JSON array of the envelopes addressed to this machine.
    updraft::base::Json deliverable(const std::string& machine, const std::vector<std::string>& groups,
                                    const Seen& seen, updraft::base::TimePoint now) const;
    static constexpr std::size_t kMaxChunk = 20 * 1024;         // a chunk's text (the agent sends at most 16 KiB)
    static constexpr std::int64_t kMaxOutput = 4 * 1024 * 1024; // per command and machine; later chunks are dropped
    static constexpr int kMaxChunksPerPage = 200;

    bool storeResult(const updraft::base::Json& entry, const std::string& now) const;
    static constexpr std::int64_t kMostLogs = 2000;
    bool roomForLog(const std::string& id, const std::string& machine) const;
    bool storeOutput(const updraft::base::Json& entry, const std::string& now) const;
    // nullopt when there is no such command.
    std::optional<updraft::base::Json> machines(const std::string& id) const;
    std::optional<updraft::base::Json> output(const std::string& id, const std::string& machine,
                                              std::int64_t after) const;
    // The runs of a scheduled script, newest first, at most kMaxJobs; machine "" = on all of them. nullopt: no such
    // command, or it has no schedule.
    std::optional<updraft::base::Json> runs(const std::string& id, const std::string& machine) const;
    static constexpr int kMaxInstallLogs = 50; // listed per machine, newest first
    bool storeInstallLog(const updraft::base::Json& entry, const std::string& now) const;
    updraft::base::Json installs(const std::string& machine) const;
    std::optional<updraft::base::Json> installOutput(const std::string& machine, const std::string& log,
                                                     std::int64_t after) const;
    updraft::base::Json list(updraft::base::TimePoint now) const; // {"commands":[...]}
    static constexpr int kMaxJobs = 200;
    updraft::base::Json jobs(const std::string& machine) const; // machine "" = the whole fleet
    std::optional<updraft::base::Json> envelope(const std::string& id) const;
    std::optional<updraft::base::Json> script(const std::string& id) const; // nullopt when there is no such command

    // The command in an envelope, its signatures not checked; nullopt and *why when malformed.
    static std::optional<updraft::fleet::Command> open(std::string_view envelope, std::string* why);
    std::string commandOf(const updraft::base::Json& result) const; // its id, or the one with its payload_sha256
    static std::string taskOrSelf(const std::string& id); // the command that a run of a scheduled script belongs to
    static updraft::db::Value approversOf(const updraft::base::Json& result);
    static updraft::base::Json approversJson(const std::string& stored);
    static std::string
    subject(const updraft::fleet::Command& command); // the product column: product, fetch file or netboot host names
    static bool validResult(const std::string& machine, const std::string& command, const std::string& outcome,
                            const std::string& code);
    static bool allOf(const std::string& s, std::size_t min, std::size_t max, bool (*ok)(char));
    std::map<std::string, updraft::base::Json>
    countsOf(const updraft::db::Rows& commands) const; // by id, the first column
    static updraft::base::Json resultJson(const updraft::db::Row& q);
    static updraft::base::Json resultExtras(const updraft::base::Json& o);
    updraft::base::Json page(const std::string& log, const std::string& machine,
                             std::int64_t after) const; // chunks, next, more
    bool installEnded(const std::string& machine, const std::string& log, bool* truncated) const;

private:
    // The two kinds of subject(): one text (nullopt: this action has none), or a list of names.
    static std::optional<std::string> singleSubject(const updraft::fleet::Command& command);
    static std::vector<std::string> subjectNames(const updraft::fleet::Command& command);
    // For list(): what the product column holds when it is no product, under its own name. `q`: a row of that query.
    static void nameSubject(updraft::base::Json* entry, const updraft::db::Row& q);

    updraft::db::Database& m_db;
};
