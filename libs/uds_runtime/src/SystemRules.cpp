#include "updraft/uds/SystemRules.h"

#include "updraft/uds/FirewallRule.h"
#include "updraft/uds/TaskDef.h"

#include "updraft/uds/Strings.h"

#include "updraft/base/Process.h"
#include "updraft/base/Text.h"

#include <algorithm>

namespace updraft::uds
{

using base::Text;

namespace
{

int digitsAt(const std::string& s, std::size_t at) // "HH:MM" parts; validTime has checked the shape
{
    int n = 0;

    return Text::fixedDigits(s, at, 2, &n) ? n : 0;
}

} // namespace

// QDir::toNativeSeparators: backslashes on a Windows host only (the commands run on the host that builds them).
std::string SystemRules::nativePath(std::string p)
{
#ifdef _WIN32
    for (char& c : p)
    {
        if (c == '/')
        {
            c = '\\';
        }
    }
#endif

    return p;
}

std::string SystemRules::upperAscii(std::string s)
{
    for (char& c : s)
    {
        if (c >= 'a' && c <= 'z')
        {
            c = char(c - 'a' + 'A');
        }
    }

    return s;
}

bool SystemRules::isBlank(const std::string& s)
{
    return Text::trimmedUnicode(s).empty();
}

std::vector<std::string> SystemRules::argvOf(const TaskDef& t)
{
    std::vector<std::string> list{ t.command };

    if (!isBlank(t.args))
    {
        for (std::string& w : base::Process::splitCommand(t.args))
        {
            list.push_back(std::move(w));
        }
    }

    return list;
}

bool SystemRules::installed(const char* tool)
{
    return !base::Process::findExecutable(tool).empty();
}

bool SystemRules::validTime(const std::string& t)
{
    int h = 0;
    int m = 0;

    return t.size() == 5 && t[2] == ':' && Text::fixedDigits(t, 0, 2, &h) && Text::fixedDigits(t, 3, 2, &m) &&
           h <= 23 && m <= 59;
}

bool SystemRules::hasControlChars(const std::string& s)
{
    for (const char c : s)
    {
        if (static_cast<unsigned char>(c) < 0x20 || c == 0x7f)
        {
            return true;
        }
    }

    return false;
}

std::string SystemRules::systemdArg(const std::string& arg)
{
    std::string text;

    for (const char c : arg)
    {
        if (c == '\\' || c == '"')
        {
            text += '\\';
        }

        if (c == '%' || c == '$')
        {
            text += c; // %% and $$: no specifier or variable expansion
        }

        text += c;
    }

    return '"' + text + '"';
}

std::string SystemRules::systemdText(const std::string& text)
{
    return Text::replaceAll(text, "%", "%%");
}

std::string SystemRules::desktopExecArg(const std::string& arg)
{
    // Desktop Entry spec: inside double quotes, escape " ` $ and \ with a backslash; then the key's own \ escaping
    // doubles every backslash
    // Quotes only where needed: xdg-mime takes them for a part of the program's name and passes over the entry.
    const auto plain = [](char c)
    {
        return Text::contains("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789/._-+:,@%",
                              std::string(1, c));
    };

    if (!arg.empty() && std::ranges::all_of(arg, plain))
    {
        return Text::replaceAll(arg, "%", "%%");
    }

    std::string text;

    for (const char c : arg)
    {
        if (c == '"' || c == '`' || c == '$' || c == '\\')
        {
            text += '\\';
        }

        text += c;
    }

    text = Text::replaceAll(Text::replaceAll(text, "\\", "\\\\"), "%", "%%");
    return '"' + text + '"';
}

std::string SystemRules::shellArg(const std::string& arg)
{
    return '\'' + Text::replaceAll(arg, "'", "'\\''") + '\'';
}

std::string SystemRules::haikuJob(const std::string& name, const std::vector<std::string>& argv, bool onDemand,
                                  std::string* error)
{
    if (argv.empty() || argv[0].empty() || Text::contains(argv[0], "="))
    {
        if (error)
        {
            *error = "a service's program needs a name without = on Haiku"; // env would take it for a variable
        }

        return {};
    }

    // launch_daemon puts folders in for words like $HOME and has no way to write a plain $
    const auto cannotBeWritten = [](const std::string& word)
    {
        return hasControlChars(word) || Text::contains(word, "$");
    };

    if (std::any_of(argv.begin(), argv.end(), cannotBeWritten))
    {
        if (error)
        {
            *error = "a service's command cannot have a $ or a control character on Haiku";
        }

        return {};
    }

    // Haiku (beta 6) hands a job its own path again as the first argument. env takes that for the program to run,
    // itself, and then runs ours.
    std::string line = " \"/bin/env\" \"HOME=/boot/home\""; // the one user's; a job gets none

    for (const std::string& word : argv)
    {
        line += " \"" + Text::replaceAll(Text::replaceAll(word, "\\", "\\\\"), "\"", "\\\"") + '"';
    }

    return "service " + name + " {\n\tlaunch" + line + '\n' + (onDemand ? "\ton_demand\n" : "") + "}\n";
}

SystemRules::Commands SystemRules::windowsFirewallAdd(const FirewallRule& rule)
{
    Command command
    {
        "netsh",
        "advfirewall",
        "firewall",
        "add",
        "rule",
        "name=" + rule.name,
        "dir=in",
        "action=allow",
        "enable=yes"
    };

    if (!rule.program.empty())
    {
        command.push_back("program=" + nativePath(rule.program));
    }

    if (rule.port > 0)
    {
        command.push_back("protocol=" + upperAscii(rule.proto));
        command.push_back("localport=" + std::to_string(rule.port));
    }

    return { command };
}

SystemRules::Commands SystemRules::macFirewallAdd(const FirewallRule& rule, std::string* note)
{
    if (rule.port > 0 && note)
    {
        *note = "the macOS application firewall filters by program, not port; the port was ignored";
    }

    if (rule.program.empty())
    {
        if (note)
        {
            *note = "macOS firewall rules need a program";
        }

        return {};
    }

    const std::string tool = "/usr/libexec/ApplicationFirewall/socketfilterfw";

    return { { tool, "--add", rule.program }, { tool, "--unblockapp", rule.program } };
}

SystemRules::Commands SystemRules::firewallAdd(const std::string& os, const FirewallRule& rule, std::string* note)
{
    if (os == "windows")
    {
        return windowsFirewallAdd(rule);
    }

    if (os == "macos")
    {
        return macFirewallAdd(rule, note);
    }

    if (os == "haiku")
    {
        if (note)
        {
            *note = "Haiku has no firewall; there is nothing to open";
        }

        return {};
    }

    // linux: ufw or firewalld, whichever is installed
    if (rule.port <= 0)
    {
        if (note)
        {
            *note = "Linux firewalls filter by port; give /port (program-only rule skipped)";
        }

        return {};
    }

    const std::string spec = std::to_string(rule.port) + "/" + rule.proto;

    if (installed("ufw"))
    {
        return { { "ufw", "allow", spec } };
    }

    if (installed("firewall-cmd"))
    {
        return { { "firewall-cmd", "--permanent", "--add-port=" + spec }, { "firewall-cmd", "--reload" } };
    }

    if (note)
    {
        *note = "no supported firewall (ufw, firewalld) found; nothing changed";
    }

    return {};
}

SystemRules::Commands SystemRules::firewallRemove(const std::string& os, const FirewallRule& r)
{
    if (os == "windows")
    {
        return { { "netsh", "advfirewall", "firewall", "delete", "rule", "name=" + r.name } };
    }

    if (os == "macos")
    {
        if (r.program.empty())
        {
            return {};
        }

        return { { "/usr/libexec/ApplicationFirewall/socketfilterfw", "--remove", r.program } };
    }

    if (r.port <= 0 || os == "haiku")
    {
        return {};
    }

    const std::string spec = std::to_string(r.port) + "/" + r.proto;

    if (installed("ufw"))
    {
        return { { "ufw", "delete", "allow", spec } };
    }

    if (installed("firewall-cmd"))
    {
        return { { "firewall-cmd", "--permanent", "--remove-port=" + spec }, { "firewall-cmd", "--reload" } };
    }

    return {};
}

SystemRules::Commands SystemRules::windowsTaskCreate(const TaskDef& t)
{
    std::string tr = '"' + nativePath(t.command) + '"';

    if (const std::string args = Strings::windowsCommand(t.args); !isBlank(args))
    {
        tr += ' ' + args;
    }

    Command command
    {
        "schtasks",
        "/Create",
        "/TN",
        t.name,
        "/TR",
        tr,
        "/F"
    };

    if (t.trigger == "boot")
    {
        command.insert(command.end(), { "/SC", "ONSTART" });
    }
    else if (t.trigger == "daily")
    {
        command.insert(command.end(), { "/SC", "DAILY", "/ST", t.at });
    }
    else
    {
        command.insert(command.end(), { "/SC", "ONLOGON" });
    }

    if (!t.user)
    {
        command.insert(command.end(), { "/RU", "SYSTEM" });
    }

    return { command };
}

SystemRules::Commands SystemRules::windowsTaskDelete(const std::string& name)
{
    return { { "schtasks", "/Delete", "/TN", name, "/F" } };
}

std::string SystemRules::launchdPlist(const std::string& label, const std::vector<std::string>& argv,
                                      base::Plist::Dict rest, std::string* error)
{
    base::Plist::Dict dict
    {
        {
            "Label",
            label
        },
        {
            "ProgramArguments",
            base::Plist::strings(argv)
        }
    };

    for (auto& entry : rest)
    {
        dict.push_back(std::move(entry));
    }

    return base::Plist(std::move(dict)).toXml(error);
}

std::string SystemRules::launchdTaskPlist(const TaskDef& t, std::string* error)
{
    if (t.trigger == "daily")
    {
        return launchdPlist(
            t.name, argvOf(t),
            {
                {
                    "StartCalendarInterval",
                    base::Plist::Dict
                    {
                        { "Hour", base::Plist::integer(digitsAt(t.at, 0)) },
                        { "Minute", base::Plist::integer(digitsAt(t.at, 3)) }
                    }
                }
            },
            error);
    }

    // logon (agents) / boot (daemons): when launchd loads it
    return launchdPlist(t.name, argvOf(t), { { "RunAtLoad", base::Plist::boolean(true) } }, error);
}

std::string SystemRules::systemdTaskService(const TaskDef& t)
{
    std::vector<std::string> parts;

    for (const std::string& s : argvOf(t))
    {
        parts.push_back(systemdArg(s));
    }

    return "[Unit]\nDescription=" + systemdText(t.name) +
           "\n\n[Service]\nType=oneshot\nExecStart=" + Text::join(parts, " ") + "\n";
}

std::string SystemRules::systemdTaskTimer(const TaskDef& t)
{
    // boot, and logon for user timers: the user manager starts with the session
    const std::string when =
        t.trigger == "daily" ? "OnCalendar=*-*-* " + t.at + ":00\nPersistent=true\n" : std::string("OnBootSec=1min\n");

    return "[Unit]\nDescription=Timer for " + t.name + "\n\n[Timer]\n" + when + "\n[Install]\nWantedBy=timers.target\n";
}

} // namespace updraft::uds
