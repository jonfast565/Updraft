#include "updraft/uds/SystemRules.h"
#include "updraft/base/Xml.h"

#include "Test.h"
#include <string>
#include <vector>

// The Qt generators SystemRules replaced, kept to compare against on random input.
namespace reference {

struct FirewallRule {
    std::string name;
    std::string program;         // executable the rule applies to (may be empty when a port is given)
    int port = 0;            // 0 = any port
    std::string proto = std::string("tcp");
};

struct TaskDef {
    std::string name;
    std::string command;
    std::string args;
    std::string trigger = std::string("logon");   // logon | boot | daily
    std::string at = std::string("03:00");        // HH:MM, daily only
    bool user = true;                            // per-user (no admin) instead of system-wide
};

// Command lines (program + arguments) that add / remove the rule; `os` is windows | macos | linux. `*note` explains
// what could not be expressed (e.g. program-only rules on Linux).
std::vector<std::vector<std::string>> firewallAdd(const std::string &os, const FirewallRule &r, std::string *note);
std::vector<std::vector<std::string>> firewallRemove(const std::string &os, const FirewallRule &r);

std::vector<std::vector<std::string>> windowsTaskCreate(const TaskDef &t);
std::vector<std::vector<std::string>> windowsTaskDelete(const std::string &name);
std::string launchdTaskPlist(const TaskDef &t);

std::string systemdTaskService(const TaskDef &t);
std::string systemdTaskTimer(const TaskDef &t);

bool validTime(const std::string &hhmm);

// Text written into unit files, .desktop entries and shell scripts may come from the user (custom page answers,
// --set). A control character (a line break would start a new key or command) is refused by the ops; everything else
// is quoted for the format it lands in.
bool hasControlChars(const std::string &s);
std::string systemdArg(const std::string &arg);         // one ExecStart= word
std::string systemdText(const std::string &text);       // Description= (specifiers escaped)
std::string desktopExecArg(const std::string &arg);     // one Exec= word of a .desktop entry
std::string shellArg(const std::string &arg);           // one POSIX sh word

} // namespace updraft::uds::sysrules
namespace reference {







namespace {


} // namespace









} // namespace updraft::uds::sysrules

using updraft::uds::FirewallRule;
using updraft::uds::SystemRules;
using updraft::uds::TaskDef;

namespace {

} // namespace

class TstUdsSysRules {
public:
};

