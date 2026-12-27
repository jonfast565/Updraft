// +--------------------------------------------------------------------------------------------------+
// | File:        SystemRules.h                                                                       |
// | Description: Pure command / file generators behind the FirewallAllow, ScheduledTask and service  |
// |              ops.                                                                                |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Plist.h"
#include "updraft/uds/FirewallRule.h"
#include "updraft/uds/TaskDef.h"
#include "updraft/uds_runtime/Export.h"

#include <string>
#include <vector>

namespace updraft::uds
{

// Pure command / file generators behind the FirewallAllow, ScheduledTask and service ops. Nothing here touches the
// system (beyond looking up which Linux firewall is installed), so every platform's output can be checked as text on
// any host. Text is UTF-8.
class UPDRAFT_UDS_RUNTIME_EXPORT SystemRules
{
public:
    using Command = std::vector<std::string>; // program, then arguments
    using Commands = std::vector<Command>;

    // Command lines that add / remove the rule; `os` is windows | macos | linux. `*note` explains what could not be
    // expressed (e.g. program-only rules on Linux).
    static Commands firewallAdd(const std::string& os, const FirewallRule& rule, std::string* note);
    static Commands firewallRemove(const std::string& os, const FirewallRule& r);

    static Commands windowsTaskCreate(const TaskDef& t);
    static Commands windowsTaskDelete(const std::string& name);
    // launchd property lists: Label and ProgramArguments, then `rest`. Empty with *error when a value cannot be
    // carried in XML (a control character, invalid UTF-8).
    static std::string launchdTaskPlist(const TaskDef& t, std::string* error);
    static std::string launchdPlist(const std::string& label, const std::vector<std::string>& argv,
                                    base::Plist::Dict rest, std::string* error);
    // A job of Haiku's launch_daemon, which reads them when it starts. Empty with *error when a word cannot be written
    // there.
    static std::string haikuJob(const std::string& name, const std::vector<std::string>& argv, bool onDemand,
                                std::string* error);
    static std::string systemdTaskService(const TaskDef& t);
    static std::string systemdTaskTimer(const TaskDef& t);

    static bool validTime(const std::string& hhmm);

    // Text written into unit files, .desktop entries and shell scripts may come from the user (custom page answers,
    // --set). A control character (a line break would start a new key or command) is refused by the ops; everything
    // else is quoted for the format it lands in.
    static bool hasControlChars(const std::string& s);
    static std::string systemdArg(const std::string& arg);     // one ExecStart= word
    static std::string systemdText(const std::string& text);   // Description= (specifiers escaped)
    static std::string desktopExecArg(const std::string& arg); // one Exec= word of a .desktop entry
    static std::string shellArg(const std::string& arg);       // one POSIX sh word

private:
    static Commands windowsFirewallAdd(const FirewallRule& rule);
    static Commands macFirewallAdd(const FirewallRule& rule, std::string* note);
    static std::string nativePath(std::string p);
    static std::string upperAscii(std::string s);
    static bool isBlank(const std::string& s);
    static std::vector<std::string> argvOf(const TaskDef& t);
    static bool installed(const char* tool);
};

} // namespace updraft::uds
