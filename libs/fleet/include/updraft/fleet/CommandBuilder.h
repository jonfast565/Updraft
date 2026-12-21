#pragma once
#include "updraft/fleet/Command.h"

#include "updraft/base/Json.h"

namespace updraft::fleet {

// Who a command is aimed at: everybody, some host groups, or named machines.
struct CommandTarget {
    bool all = false;
    std::vector<std::string> groups;
    std::vector<std::string> machines;
    bool isEmpty() const { return !all && groups.empty() && machines.empty(); }
};

struct BuiltCommand {
    std::optional<Command> command;
    std::string error;   // plain sentence when command is empty
};

// Fills in what a publisher should not type by hand (id, serial, times) and checks the rest, so the console and
// `updraftctl fleet push` make the same commands.
class UPDRAFT_FLEET_EXPORT CommandBuilder {
public:
    static bool needsProduct(CommandAction a) { return a == CommandAction::Install || a == CommandAction::Rollback; }
    // `lastSerial`: the highest serial already queued. The new one is above it and never behind the clock.
    static BuiltCommand build(CommandAction action, std::string_view product, std::string_view version, const CommandTarget &target,
                              bool overrideWindow, base::TimePoint now, std::int64_t lastSerial, int validForMinutes = 24 * 60,
                              std::string_view acceptLicense = {});
    // A fetch command: the file's name, address, SHA-256 and size; checked again by the codec before it is returned.
    static BuiltCommand buildFetch(const Fetch &fetch, const CommandTarget &target, base::TimePoint now, std::int64_t lastSerial,
                                   int validForMinutes = 24 * 60);
    // A netboot command: the boot server's whole set of profiles (an empty set clears it); checked by the codec.
    static BuiltCommand buildNetboot(const Netboot &netboot, const CommandTarget &target, base::TimePoint now, std::int64_t lastSerial,
                                     int validForMinutes = 24 * 60);
    // A packages command (install, remove or refresh OS packages) and a vm command; both checked by their parsers.
    static BuiltCommand buildPackages(const Packages &packages, const CommandTarget &target, base::TimePoint now, std::int64_t lastSerial,
                                      int validForMinutes = 24 * 60);
    static BuiltCommand buildVms(const Vms &vms, const CommandTarget &target, base::TimePoint now, std::int64_t lastSerial,
                                 int validForMinutes = 24 * 60);
    // A run-script command; the script is checked again by the codec before it is returned.
    static BuiltCommand buildScript(const Script &script, const CommandTarget &target, base::TimePoint now, std::int64_t lastSerial,
                                    int validForMinutes = 24 * 60);
    static std::int64_t highestSerial(const base::Json &commands);   // the array from GET /admin/commands

private:
    static BuiltCommand finish(Command c, const CommandTarget &target, base::TimePoint now, std::int64_t lastSerial, int validForMinutes);
};

} // namespace updraft::fleet
