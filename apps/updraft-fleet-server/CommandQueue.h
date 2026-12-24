#pragma once
#include "updraft/base/Json.h"
#include "updraft/base/Time.h"
#include "updraft/db/Database.h"
#include "updraft/fleet/Command.h"
#include "updraft/fleet/CommandEnvelope.h"

#include <cstdint>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

// The server's side of signed commands. It is a relay: it cannot sign, and it does not (cannot) check signatures,
// because it holds no publisher key. It only checks that an envelope is well formed, still valid and addressed to
// someone, so it can route it; agents verify the signature themselves.
//
//   POST /admin/commands   a CommandSigner envelope   -> {"ok":true,"id":...}
//   GET  /admin/commands                              -> {"commands":[{id, serial, action, product, version, expires,
//                                                         applied, refused, failed, running, open}]}   open: took it, more to come
//   POST /v1/report  {"reports":[...], "machine":hex, "host_groups":[...], "after":N, "after_cosigned"?:N, "refused"?:[sha256, ...]}
//                                                     -> {"commands":[envelope, ...]}  (serial > after, not expired, addressed to it)
//                                                     commands two people signed (PendingCommands.h) count their serials apart and go
//                                                     only to an agent that sends after_cosigned; refused names envelopes it will not take
//   GET  /admin/commands/<id>/machines                -> {"machines":[{machine, outcome, code, final, exit_code, checks, started, ...}],
//                                                         action, subject, version, sent, expires, expired, targets}
//   GET  /admin/commands/<id>/output?machine=hex&after=N
//                                                     -> {"chunks":[{seq, stream, data}], "next":N, "final":bool}
//   a {"type":"command_result", machine, command, outcome: applied|refused|failed, code?} report entry feeds the counts;
//   a run-script's final result adds final, exit_code, timed_out, bytes, truncated and checks.
//   signers (at most 4 key fingerprints) says whose signatures the agent verified, or for a refusal which keys the envelope
//   names; a result may name its command by payload_sha256 when the agent would not read the payload.
//   a fetch command keeps its file name in the product column; the list shows it as "file".
//   a netboot command keeps its host names there ("web01, web02"); the list shows them as "hosts".
//   a {"type":"command_output", machine, command, seq, stream: out|err|file, data} entry is one chunk of a script's output, or of
//   an install log (command is then the log id).
//   a {"type":"install_log", machine, log, product, version, kind, state: running|succeeded|failed|rolledback|held|handed-off} entry
//   starts or ends an install log (report.install_logs). A job a fleet command started uses the command's id as its log.
//   GET  /admin/machines/<id>/installs                -> {"installs":[{log, product, version, kind, state, started, updated, ...}]}
//   GET  /admin/machines/<id>/installs/<log>/output?after=N   -> as the command output above
//   GET  /admin/jobs[?machine=hex]                    -> {"jobs":[{command, machine, action, subject, version, interpreter?, sent, updated, outcome,
//                                                         code, final, exit_code?, checks?, output_bytes, install?}]}   newest first, at most 200;
//                                                         what the agents reported for every signed command except check-now/pause/resume
//   GET  /admin/commands/<id>/script                  -> {"command", "action", "sent", "source":"server", "verified":false,
//                                                         "script":{interpreter, body, args, timeout_sec, checks[]} | null, "body_sha256"}
//                                                         the body of the stored envelope; the server holds no key, so it is its copy, not a verified one
//   GET  /admin/commands/<id>/envelope                -> {"command", "envelope": as it was signed}: for signing it again; the reader checks it
class CommandQueue {
public:
    static constexpr int kMaxPerDelivery = 20;
    static constexpr int kMaxStored = 500;

    explicit CommandQueue(updraft::db::Database &db) : m_db(db) {}

    bool createTables(std::string *err) const;
    // Empty on success (and *id set), otherwise the reason.
    std::string enqueue(std::string_view envelope, updraft::base::TimePoint now, std::string *id) const;
    // The steps enqueue and PendingCommands share: room for one more, an id or serial in use, and a complete envelope
    // into the queue (empty on success, otherwise the reason).
    bool acceptsMore() const;
    bool taken(const std::string &id, std::int64_t serial) const;
    std::string store(const updraft::fleet::CommandEnvelope &envelope, updraft::base::TimePoint now) const;
    // What an agent says it has already taken or refused, from its report.
    struct Seen {
        std::int64_t after = 0;                      // the highest serial it accepted
        std::optional<std::int64_t> afterCosigned;   // the same for two signatures; absent = it takes none of those
        std::set<std::string> refused;               // SHA-256 of envelopes it has refused
        static Seen of(const updraft::base::Json &report);
    };
    // A JSON array of the envelopes addressed to this machine.
    updraft::base::Json deliverable(const std::string &machine, const std::vector<std::string> &groups, const Seen &seen,
                                    updraft::base::TimePoint now) const;
    updraft::base::Json deliverable(const std::string &machine, const std::vector<std::string> &groups, std::int64_t after,
                                    updraft::base::TimePoint now) const { return deliverable(machine, groups, Seen{after, {}, {}}, now); }
    static constexpr std::size_t kMaxChunk = 20 * 1024;               // a chunk's text (the agent sends at most 16 KiB)
    static constexpr std::int64_t kMaxOutput = 4 * 1024 * 1024;        // per command and machine; later chunks are dropped
    static constexpr int kMaxChunksPerPage = 200;

    bool storeResult(const updraft::base::Json &entry, const std::string &now) const;
    bool storeOutput(const updraft::base::Json &entry, const std::string &now) const;
    // nullopt when there is no such command.
    std::optional<updraft::base::Json> machines(const std::string &id) const;
    std::optional<updraft::base::Json> output(const std::string &id, const std::string &machine, std::int64_t after) const;
    static constexpr int kMaxInstallLogs = 50;   // listed per machine, newest first
    bool storeInstallLog(const updraft::base::Json &entry, const std::string &now) const;
    updraft::base::Json installs(const std::string &machine) const;
    std::optional<updraft::base::Json> installOutput(const std::string &machine, const std::string &log, std::int64_t after) const;
    updraft::base::Json list(updraft::base::TimePoint now) const;   // {"commands":[...]}
    static constexpr int kMaxJobs = 200;
    updraft::base::Json jobs(const std::string &machine) const;     // machine "" = the whole fleet
    std::optional<updraft::base::Json> envelope(const std::string &id) const;
    std::optional<updraft::base::Json> script(const std::string &id) const;   // nullopt when there is no such command

    // The command in an envelope, its signature not checked (the server holds no key); nullopt and *why when malformed.
    static std::optional<updraft::fleet::Command> open(std::string_view envelope, std::string *why);
    std::string commandOf(const updraft::base::Json &result) const;   // its id, or the one with its payload_sha256
    static updraft::db::Value signersOf(const updraft::base::Json &result);
    static updraft::base::Json signersJson(const std::string &stored);
    static std::string subject(const updraft::fleet::Command &c);   // the product column: product, fetch file or netboot host names
    static bool validResult(const std::string &machine, const std::string &command, const std::string &outcome, const std::string &code);
    static bool allOf(const std::string &s, std::size_t min, std::size_t max, bool (*ok)(char));
    updraft::base::Json countsOf(const std::string &id) const;
    static updraft::base::Json resultJson(const updraft::db::Row &q);
    static updraft::base::Json resultExtras(const updraft::base::Json &o);
    updraft::base::Json page(const std::string &log, const std::string &machine, std::int64_t after) const;   // chunks, next, more
    bool installEnded(const std::string &machine, const std::string &log, bool *truncated) const;

    updraft::db::Database &m_db;
};
