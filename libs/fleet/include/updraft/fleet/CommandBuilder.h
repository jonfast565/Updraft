// +--------------------------------------------------------------------------------------------------+
// | File:        CommandBuilder.h                                                                    |
// | Description: Fills in what a publisher should not type by hand (id, serial, times) and checks    |
// |              the rest, so the console and `updraftctl fleet push` make the same commands.        |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"
#include "updraft/fleet/BuiltCommand.h"
#include "updraft/fleet/Command.h"
#include "updraft/fleet/CommandAction.h"
#include "updraft/fleet/CommandTarget.h"
#include "updraft/fleet/Export.h"
#include "updraft/fleet/Fetch.h"
#include "updraft/fleet/JobControl.h"
#include "updraft/fleet/Script.h"

namespace updraft::fleet
{

// Fills in what a publisher should not type by hand (id, serial, times) and checks the rest, so the console and
// `updraftctl fleet push` make the same commands.
class UPDRAFT_FLEET_EXPORT CommandBuilder
{
public:
    static bool needsProduct(CommandAction a)
    {
        return a == CommandAction::Install || a == CommandAction::Rollback || a == CommandAction::Uninstall;
    }

    // A macro acts on whatever is in front when it arrives, and the server decides when that is: so not much later.
    static constexpr int kMacroMinutes = 15;
    // `lastSerial`: the highest serial already queued. The new one is above it and never behind the clock.
    static BuiltCommand build(CommandAction action, std::string_view product, std::string_view version,
                              const CommandTarget& target, bool overrideWindow, base::TimePoint now,
                              std::int64_t lastSerial, int validForMinutes = 24 * 60,
                              std::string_view acceptLicense = {});
    // A fetch command: the file's name, address, SHA-256 and size; checked again by the codec before it is returned.
    static BuiltCommand buildFetch(const Fetch& fetch, const CommandTarget& target, base::TimePoint now,
                                   std::int64_t lastSerial, int validForMinutes = 24 * 60);
    // A file-job command, to be sealed before it goes anywhere.
    static BuiltCommand buildFileJob(const FileJob& job, const CommandTarget& target, base::TimePoint now,
                                     std::int64_t lastSerial, int validForMinutes = 24 * 60);
    // A netboot command: the boot server's whole set of profiles (an empty set clears it); checked by the codec.
    static BuiltCommand buildNetboot(const Netboot& netboot, const CommandTarget& target, base::TimePoint now,
                                     std::int64_t lastSerial, int validForMinutes = 24 * 60);
    // A packages command (install, remove or refresh OS packages) and a vm command; both checked by their parsers.
    static BuiltCommand buildPackages(const Packages& packages, const CommandTarget& target, base::TimePoint now,
                                      std::int64_t lastSerial, int validForMinutes = 24 * 60);
    static BuiltCommand buildVms(const Vms& vms, const CommandTarget& target, base::TimePoint now,
                                 std::int64_t lastSerial, int validForMinutes = 24 * 60);
    // A collect command: names of the owners' lists.
    static BuiltCommand buildCollect(const Collect& collect, const CommandTarget& target, base::TimePoint now,
                                     std::int64_t lastSerial, int validForMinutes = 24 * 60);
    // A wake command, for a machine that is awake on the sleeping ones' network. One that comes hours late helps
    // nobody.
    static constexpr int kWakeMinutes = 120;
    static BuiltCommand buildWake(const Wake& wake, const CommandTarget& target, base::TimePoint now,
                                  std::int64_t lastSerial, int validForMinutes = kWakeMinutes);
    // A job command: stop, pause or resume the work of the command `job.command` (one id, as push printed it).
    static BuiltCommand buildJob(const JobControl& job, const CommandTarget& target, base::TimePoint now,
                                 std::int64_t lastSerial, int validForMinutes = 24 * 60);
    // A vm command for VMs this publisher's agent already made: one op (start, stop, suspend, resume, delete) on each
    // name, or a snapshot op (snapshot, revert, delete-snapshot) with the snapshot's exact name.
    static BuiltCommand buildVmOp(VmEntry::Op op, const std::vector<std::string>& names, const CommandTarget& target,
                                  base::TimePoint now, std::int64_t lastSerial, int validForMinutes = 24 * 60,
                                  std::string_view snapshot = {});
    // A desktop grant for one machine, and a macro. Who asks is whose key signs it.
    static BuiltCommand buildDesktop(const DesktopGrant& grant, const std::string& machine, base::TimePoint now,
                                     std::int64_t lastSerial, int validForMinutes);
    static BuiltCommand buildTerminal(const TerminalGrant& grant, const std::string& machine, base::TimePoint now,
                                      std::int64_t lastSerial, int validForMinutes);
    static BuiltCommand buildManage(const ManageGrant& grant, const std::string& machine, base::TimePoint now,
                                    std::int64_t lastSerial, int validForMinutes);
    static BuiltCommand buildFiles(const FilesGrant& grant, const std::string& machine, base::TimePoint now,
                                   std::int64_t lastSerial, int validForMinutes);
    static BuiltCommand buildMacro(const Macro& macro, const CommandTarget& target, base::TimePoint now,
                                   std::int64_t lastSerial, int validForMinutes = kMacroMinutes);
    // A run-script command; the script is checked again by the codec before it is returned.
    static BuiltCommand buildScript(const Script& script, const CommandTarget& target, base::TimePoint now,
                                    std::int64_t lastSerial, int validForMinutes = 24 * 60);
    // The same with times of its own (TaskSchedule), counted from when the command is issued.
    static BuiltCommand scheduled(BuiltCommand script, const TaskSchedule& schedule);
    // Locks or unlocks a local account, or gives or takes its administrator rights.
    static BuiltCommand buildAccount(const AccountChange& change, const CommandTarget& target, base::TimePoint now,
                                     std::int64_t lastSerial, int validForMinutes = 24 * 60);
    // A message for the people at the machines. A machine nobody uses in that time never shows it.
    static BuiltCommand buildMessage(const UserMessage& message, const CommandTarget& target, base::TimePoint now,
                                     std::int64_t lastSerial, int validForMinutes = 24 * 60);
    // `sent` once more, for `target` and valid as long as it was: a new id, serial and times. Only what makes sense
    // twice.
    static bool repeatable(CommandAction a);
    static BuiltCommand again(const Command& sent, const CommandTarget& target, base::TimePoint now,
                              std::int64_t lastSerial);
    // The same command made for two signatures (Command::cosign), checked again: it is one more thing the codec reads.
    static BuiltCommand byTwoPeople(BuiltCommand built);
    // `commands`: the array from GET /admin/commands. `account`: whose serials; every account counts its own. Those
    // above `ceiling` are left out: machines refused them (CommandVerifier::highestAllowedSerial), and counting on from
    // one would get every later command refused.
    static std::int64_t highestSerial(const base::Json& commands, std::string_view account, std::int64_t ceiling);

private:
    struct Refusal
    {
        std::string before; // the parser's reason
        std::string after;
    };

    template <class T>
    static BuiltCommand buildPart(CommandAction action, T Command::* part, const T& given, const Refusal& words,
                                  const CommandTarget& target, base::TimePoint now, std::int64_t lastSerial,
                                  int validForMinutes);
    static CommandTarget only(const std::string& machine);
    static BuiltCommand refuse(std::string why);
    static std::string fillAction(Command& c, std::string_view product, std::string_view version, bool overrideWindow,
                                  std::string_view acceptLicense);

    static std::string wireOf(Command c);
    static BuiltCommand finish(Command c, const CommandTarget& target, base::TimePoint now, std::int64_t lastSerial,
                               int validForMinutes);
};

} // namespace updraft::fleet
