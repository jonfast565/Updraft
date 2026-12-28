// +--------------------------------------------------------------------------------------------------+
// | File:        Verbs.h                                                                             |
// | Description: The verbs, one handler each.                                                        |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "Admin.h"
#include "FleetCommand.h"
#include "SecondApproval.h"
#include "SnapshotFirst.h"
#include "TrustOption.h"
#include "updraft/base/CommandLine.h"
#include "updraft/base/Time.h"
#include "updraft/fleet/AuditEntry.h"
#include "updraft/fleet/AuditPage.h"
#include "updraft/fleet/BuiltCommand.h"
#include "updraft/fleet/Command.h"
#include "updraft/fleet/CommandAction.h"
#include "updraft/fleet/CommandBuilder.h"
#include "updraft/fleet/CommandTarget.h"
#include "updraft/fleet/CommandVerifier.h"
#include "updraft/fleet/MachineTags.h"
#include "updraft/keys/ApprovalKey.h"
#include "updraft/model/Trust.h"
#include "updraft/sealed_script/PageReader.h"

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <iostream>
#include <memory>
#include <optional>
#include <utility>

class SealedCommand;

// The verbs, one handler each.
class Verbs
{
public:
    static constexpr int kOk = 0;
    static constexpr int kUsage = 2;

    static std::string num(const updraft::base::Json& v) { return std::to_string(v.asInt()); }

    static int fail(const std::string& why)
    {
        std::cerr << "error: " << why << "\n";
        return kFail;
    }

    // updraftctl fleet macro check FILE: reads a macro as an agent would, without sending it anywhere.
    static int macro(const std::vector<std::string>& args);

    // Files into DIR, none of them over one that is already there.
    static int writeNew(const std::string& dir, const std::vector<std::pair<std::string, std::string>>& files);

    // updraftctl fleet netboot example --kind debian|ubuntu|rhel|windows|proxmox --dir DIR [--arch arm64] [--hypervisor
    // vmware|qemu]: a profiles file and its answer file to start from. netboot windows-files: WinPE's files out of an
    // install ISO.
    static int netboot(const std::vector<std::string>& args);

private:
    static constexpr int kFail = 1;

    static std::string padded(std::string s, std::size_t width)
    {
        return s.size() < width ? s + std::string(width - s.size(), ' ') : s;
    }

    static void printJson(const updraft::base::Json& j) { std::cout << j.dump(4) << "\n"; }

public:
    explicit Verbs(const updraft::base::CommandLine& p)
        : m_p(p),
          m_admin(p.value("server"), FleetCommand::tokenFor(p.value("server"), p.value("token-file")))
    {}

    int machines() const;

    int compliance() const;

    int complianceCsv(const updraft::base::Json& rules) const;

    int runs() const;

    int push() const;

    static std::string oneMachine(const updraft::fleet::CommandTarget& t)
    {
        return t.machines.size() == 1 ? t.machines[0] : "ID";
    }

    // Who the push is for. A condition or a tag is judged now and becomes the machines it holds for: only names are
    // signed.
    int readTarget(updraft::fleet::CommandTarget* target) const;

    // --where, or --tag as a condition; "" for neither.
    std::string condition() const
    {
        return m_p.isSet("where") ? m_p.value("where") : updraft::fleet::MachineTags::condition(m_p.values("tag"));
    }

    std::optional<updraft::base::Json> found(const std::string& where, std::string* why) const
    {
        return FleetCommand::find(m_p.value("server"),
                                  FleetCommand::tokenFor(m_p.value("server"), m_p.value("token-file")), where, why);
    }

    static std::string tagsOf(const updraft::base::Json& m);

    static std::string summary(const updraft::base::Json& r)
    {
        const auto size = r["machines"].size();
        const std::string unknown =
            r["undetermined"].asInt() > 0 ? ", " + num(r["undetermined"]) + " can't be judged" : std::string();

        return std::to_string(size) + (size == 1 ? " machine matches" : " machines match") + unknown;
    }

    // fleet output: the script's output so far (stdout here, stderr on stderr), then its result. --follow waits for the
    // end. fleet installs --machine ID: the machine's recent installs and their log ids, newest first.
    int installs() const;

    // fleet output --log: an install's log instead (report.install_logs; the log ids come from fleet installs).
    int output() const;

    // Automation signed it, so no key here opens what it wrote; the server does. That the server says so is only the
    // reason to look.
    bool automatic(const std::string& id, updraft::sealed_script::PageReader& reader) const
    {
        std::string why;
        const auto answer = m_admin.call("GET", "/admin/commands/" + id + "/machines", {}, &why);

        return answer && (*answer)["automatic"].asBool() && approvedByAutomation(id, reader);
    }

    bool approvedByAutomation(const std::string& id, updraft::sealed_script::PageReader& reader) const
    {
        std::string why;
        const auto approvedAs = m_admin.call("GET", updraft::sealed_script::PageReader::envelopePath(id), {}, &why);

        return approvedAs && reader.automatic(id, *approvedAs);
    }

    // The output as it comes and then the result; kPending when it has not ended after `minutes` (0: no waiting).
    int follow(const std::string& id, const std::string& log, const std::string& machine, int minutes,
               updraft::sealed_script::PageReader* reader = nullptr, bool automatic = false) const;

    int files() const;

    int pending() const { return withTrust(&SecondApproval::pending); }

    int approve() const { return withTrust(&SecondApproval::approve); }

    int deny() const { return secondApprover().deny(); }

    int status() const;

    // fleet audit: the newest entries of the server's own record, or with --after N everything since entry N.
    int audit() const;

private:
    // What a push asks for: the part of its action, and the machines.
    struct PushContent
    {
        updraft::fleet::CommandAction action = updraft::fleet::CommandAction::CheckNow;
        updraft::fleet::Script script;
        std::optional<updraft::fleet::TaskSchedule> times;
        updraft::fleet::UserMessage message;
        updraft::fleet::AccountChange account;
        updraft::fleet::Fetch fetch;
        updraft::fleet::Netboot netboot;
        updraft::fleet::Packages packages;
        updraft::fleet::Vms vms;
        updraft::fleet::JobControl job;
        updraft::fleet::Collect collect;
        updraft::fleet::Macro macro;
        updraft::fleet::Wake wake;
        updraft::fleet::CommandTarget target;
    };

    // Who approves a push, and how it goes out.
    struct PushWay
    {
        std::optional<SnapshotFirst> first;
        updraft::keys::ApprovalKey key;
        std::optional<updraft::Trust> trust;
        std::string account;
        bool needsTwo = false;
        int minutes = 0;                       // how long it stays valid
        std::shared_ptr<SealedCommand> sealed; // a script
    };

    // These say what is wrong on stderr.
    bool readContent(PushContent* content) const;
    bool readTimes(PushContent* content) const;
    bool readPart(PushContent* content) const; // what the action needs besides a script

    // Finds the key and whose it is. Anything but kOk ends the push.
    int readApproval(const PushContent& content, PushWay* way) const;
    static std::string pushProblem(const PushContent& content, const PushWay& way);
    int minutesOf(const PushContent& content, const PushWay& way) const;

    updraft::fleet::BuiltCommand buildClear(const PushContent& content, int minutes, std::int64_t last) const;
    updraft::fleet::BuiltCommand build(const PushContent& content, const PushWay& way, std::int64_t last) const;
    int buildAndSend(const PushContent& content, PushWay* way) const;
    int send(const PushContent& content, const PushWay& way, const updraft::fleet::Command& command) const;

    // What to look at next, and with which command.
    void sayNext(const PushContent& content, int minutes, const std::string& id, std::ostream& say) const;
    static bool hasOutput(const PushContent& content);

    // One page of what follow() shows.
    std::optional<updraft::base::Json> outputPage(const std::string& path, const std::string& log,
                                                  const std::string& machine, std::int64_t after,
                                                  std::string* why) const;
    static void printChunks(const updraft::base::Json& page);
    // The exit code after the last page: of `log`, or without one of the command `id`.
    int finish(const updraft::base::Json& page, const std::string& id, const std::string& log,
               const std::string& machine, bool gone) const;
    void printPage(const updraft::fleet::AuditPage& page) const;

    static constexpr int kGuardedMinutes =
        60; // how long a snapshot, and a push after one, is waited for and valid; also a revert
    static constexpr int kForever = 10 * 365 * 24 * 60;
    static constexpr int kPending = -1; // no result that says how it went: never taken for a failure

    static int notKnown(const std::string& why)
    {
        std::cerr << "error: " << why << "\n";
        return kPending;
    }

    // The snapshot command signed, sent and waited for. Anything but kOk means the push must not go out. *last becomes
    // the highest serial the server holds then.
    int snapshotFirst(const SnapshotFirst& s, const std::string& key, const std::string& account,
                      std::int64_t* last) const;

    // Waits for the machines the push names, then says how to go back: as the next step when it failed.
    int afterPush(const SnapshotFirst& s, const std::string& id, updraft::sealed_script::PageReader& reader) const;

    static void printEntry(const updraft::fleet::AuditEntry& e)
    {
        const std::string details = e.details();

        std::cout << e.id << "  " << e.ts << "  " << padded(e.outcome, 7) << "  " << e.title()
                  << (e.subject.empty() ? "" : " " + e.subject) << (details.empty() ? "" : ": " + details) << "\n";
    }

    // What the answer does not hold: entries the server aged out before the first one asked for.
    void auditRange(const updraft::fleet::AuditPage& p) const;

    // Says so when the server removed what was asked for, instead of showing nothing.
    static bool saidRemoved(const updraft::base::Json& answer, const char* what);

    // What this account's next command counts on from.
    static std::int64_t highestSerial(const updraft::base::Json& commands, const std::string& account)
    {
        using namespace updraft::fleet;

        return CommandBuilder::highestSerial(commands["commands"], account,
                                             CommandVerifier::highestAllowedSerial(updraft::base::Time::now()));
    }

    SecondApproval::Call admin() const
    {
        return [this](const std::string& method, const std::string& path, const std::string& body, std::string* error)
        {
            return m_admin.call(method, path, body, error);
        };
    }

    // Denying needs no trust file: it signs nothing.
    int withTrust(int (SecondApproval::*verb)() const) const
    {
        std::string why;
        const auto trust = TrustOption::find(m_p, TrustOption::fromServer(m_p.value("server")), &why);

        return trust ? (secondApprover(*trust).*verb)() : fail(why);
    }

    SecondApproval secondApprover(updraft::Trust trust = {}) const;

    int pushFirst(const updraft::fleet::BuiltCommand& built, const std::string& secretKey) const;

    // --script FILE --interpreter NAME [--arg A]... [--timeout-min N] [--check NAME:KIND:VALUE]...
    // --url and the file's identity: --sha256 and --size, or --from-file to take both from a local copy of the same
    // file.
    bool readFetch(updraft::fleet::Fetch* f) const;

    // --profiles FILE: the boot server's whole set of profiles ({"profiles": []} clears it).
    bool readProfiles(updraft::fleet::Netboot* n) const;

    bool readPackages(updraft::fleet::Packages* p) const;

    // --op stop|pause|resume --job ID: the work of the command ID (its id, as push printed it).
    bool readJob(updraft::fleet::JobControl* j) const;

    // --op copy --vm NAME --as NEW ... --hypervisor NAME --network NAME: new VMs from one the agent made.
    bool readVmCopy(updraft::fleet::Vms* v) const;

    // --for 90 (minutes), or --for good. Never a default: the two are too different.
    bool readMinutes(std::optional<int>* out) const;

    bool readAccount(updraft::fleet::AccountChange* c) const;

    // --op start|stop|suspend|resume|delete --vm NAME ..., or snapshot|revert|delete-snapshot with --snapshot NAME too:
    // one op on VMs the agent made, with no file.
    bool readVmOp(updraft::fleet::Vms* v) const;

    // --vms FILE: {"vms": [...]} or the list itself (updraftctl fleet vm example writes one).
    bool readVms(updraft::fleet::Vms* v) const;

public:
    // --macro FILE: mouse and keyboard steps (docs/fleet-console.md).
    static bool readMacro(const std::string& file, updraft::fleet::Macro* m);

private:
    static bool hashLocal(const std::string& path, updraft::fleet::Fetch* f);

    bool readScript(updraft::fleet::Script* s) const;

    int installResult(const std::string& machine, const std::string& log, bool gone = false) const;

    int result(const std::string& id, const std::string& machine, bool truncated) const;

    // "<a> ×<n>" for each entry of a list, joined.
    static std::string counted(const updraft::base::Json& list, const std::string& name, const std::string& count,
                               const std::string& sep);

    static void printProduct(const updraft::base::Json& pr, int stale, double maxRate);

    const updraft::base::CommandLine& m_p;
    Admin m_admin;
};
