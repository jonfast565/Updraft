// Services (ServiceInstall/Remove/Start/Stop), firewall rules (FirewallAllow/Remove) and scheduled tasks
// (ScheduledTask/Remove), with their uninstall replayers. Linux uses systemd units, macOS launchd plists, Windows the
// service control manager, the firewall and schtasks (native builds only, unverified). Sandboxes write the files and
// describe the commands instead of running them.
#include "BuiltinOps.h"
#include "Platform.h"

#include "updraft/base/Fs.h"
#include "updraft/base/Process.h"
#include "updraft/base/Text.h"
#include "updraft/uds/SystemProbe.h"

#include <filesystem>
#include <optional>
#include <algorithm>
#include <cmath>

#ifdef _WIN32
#include <windows.h>
#else
#include <unistd.h>
#endif

namespace updraft::uds
{

using base::Json;
using base::Text;
using Commands = SystemRules::Commands;

namespace
{

// Names, paths and command runs shared by the three families.
class Svc
{
public:
    struct Paths
    {
        std::string file;  // unit / plist ("" on Windows)
        std::string scope; // "user" | "system"
    };

    static Paths paths(const OpEnv& env, const std::string& name, bool user)
    {
        Paths p;
        p.scope = user ? "user" : "system";

        if (env.os == "linux")
        {
            p.file = user ? env.sys.home + "/.config/systemd/user/" + name + ".service"
                          : env.sys.sysRoot + "/etc/systemd/system/" + name + ".service";
        }
        else if (env.os == "macos")
        {
            p.file = user ? env.sys.home + "/Library/LaunchAgents/" + name + ".plist"
                          : env.sys.sysRoot + "/Library/LaunchDaemons/" + name + ".plist";
        }
        else if (env.os == "haiku")
        {
            p.file = (user ? env.sys.home + "/config/settings" : env.sys.sysRoot + "/boot/system/settings") +
                     "/launch/" + name;
        }

        return p;
    }

    // [A-Za-z0-9][A-Za-z0-9._@-]{0,127}
    static bool validName(const std::string& n)
    {
        const auto alnum = [](char c)
        {
            return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9');
        };

        if (n.empty() || n.size() > 128 || !alnum(n[0]))
        {
            return false;
        }

        return std::all_of(n.begin(), n.end(),
                           [&](char c)
                           {
                               return alnum(c) || c == '.' || c == '_' || c == '@' || c == '-';
                           });
    }

    // Where firewall and task records live: <data>/Updraft/rules.
    static std::string rulesDir(const OpEnv& env)
    {
        return (env.sys.localAppData.empty() ? env.sys.home + "/.local/share" : env.sys.localAppData) +
               "/Updraft/rules";
    }

    // A record file as Qt's indented JSON wrote it.
    static std::string record(const Json& o) { return o.dump(4) + "\n"; }

    static Json parseObject(const std::string& text)
    {
        const auto doc = Json::parse(text);
        return doc && doc->isObject() ? *doc : Json(Json::Object{});
    }

    // Runs OS commands under a journal row whose undo is `undoCmds` (empty + !reversible = irreversible).
    static OpOutcome runNative(OpEnv& env, const std::string& op, const std::string& name, const Commands& cmds,
                               const Commands& undoCmds, bool reversible)
    {
        if (cmds.empty())
        {
            return {};
        }

        if (!env.record(op, { name }, undoCmds.empty() ? Undo::List{} : Undo::List{ SystemCommand::undo(undoCmds) },
                        !reversible))
        {
            return env.abortOutcome();
        }

        for (const SystemRules::Command& c : cmds)
        {
            std::string err;
            if (!SystemCommand::run(c.front(), { c.begin() + 1, c.end() }, &err))
            {
                return OpOutcome::fail(err);
            }
        }

        env.done();
        return {};
    }

    // Sandboxes only describe the commands.
    static void describe(OpEnv& env, const Commands& cmds)
    {
        for (const SystemRules::Command& c : cmds)
        {
            env.note("(sandbox) would run: " + Text::join(c, " "));
        }
    }

    static OpOutcome removeFile(OpEnv& env, const std::string& op, const std::string& path)
    {
        OpOutcome crash;
        std::string err;
        if (!removePathJournaled(env, op, path, &err, &crash))
        {
            return crash.crash ? crash : OpOutcome::fail(err);
        }

        return {};
    }

    static bool liveSystem(const OpEnv& env)
    {
        return !Reg::sandboxed(env) && !(env.os == "windows" && !kWindowsNative);
    }
};

// ---------- services ----------

// A Windows service through the Service Control Manager. Stopping waits until its process has let go of its files.
class WindowsService
{
public:
#ifdef _WIN32
    // Its command line; nullopt when there is no such service (or it cannot be asked).
    static std::optional<std::string> commandLine(const std::string& name)
    {
        const Handle scm(OpenSCManagerW(nullptr, nullptr, SC_MANAGER_CONNECT));
        const std::wstring wide(name.begin(), name.end());
        const Handle s(scm.h ? OpenServiceW(scm.h, wide.c_str(), SERVICE_QUERY_CONFIG) : nullptr);

        if (!s.h)
        {
            return std::nullopt;
        }

        alignas(QUERY_SERVICE_CONFIGW) BYTE buf[8192]; // the most the system returns
        DWORD size = 0;
        auto* c = reinterpret_cast<QUERY_SERVICE_CONFIGW*>(buf);

        if (!QueryServiceConfigW(s.h, c, sizeof buf, &size))
        {
            return std::nullopt;
        }

        return base::Fs::utf8(std::filesystem::path(c->lpBinaryPathName));
    }

    static bool running(const std::string& name)
    {
        const Handle scm(OpenSCManagerW(nullptr, nullptr, SC_MANAGER_CONNECT));
        const std::wstring wide(name.begin(), name.end());
        const Handle s(scm.h ? OpenServiceW(scm.h, wide.c_str(), SERVICE_QUERY_STATUS) : nullptr);
        SERVICE_STATUS st{};
        return s.h && QueryServiceStatus(s.h, &st) && st.dwCurrentState != SERVICE_STOPPED;
    }

    // An absent or stopped one is fine.
    static bool stop(const std::string& name, std::string* err)
    {
        const Handle scm(OpenSCManagerW(nullptr, nullptr, SC_MANAGER_CONNECT));

        if (!scm.h)
        {
            return fail(err, "opening the Service Control Manager");
        }

        const std::wstring wide(name.begin(), name.end());
        const Handle s(OpenServiceW(scm.h, wide.c_str(), SERVICE_STOP | SERVICE_QUERY_STATUS));

        if (!s.h)
        {
            return GetLastError() == ERROR_SERVICE_DOES_NOT_EXIST || fail(err, "opening the service");
        }

        stopAndWait(s.h);
        return true;
    }

    // Stops and deletes it; an absent one is fine.
    static bool remove(const std::string& name, std::string* err)
    {
        const Handle scm(OpenSCManagerW(nullptr, nullptr, SC_MANAGER_CONNECT));

        if (!scm.h)
        {
            return fail(err, "opening the Service Control Manager");
        }

        const std::wstring wide(name.begin(), name.end()); // Svc::validName allows ASCII only
        const Handle s(OpenServiceW(scm.h, wide.c_str(), SERVICE_STOP | SERVICE_QUERY_STATUS | DELETE));

        if (!s.h)
        {
            return GetLastError() == ERROR_SERVICE_DOES_NOT_EXIST || fail(err, "opening the service");
        }

        stopAndWait(s.h);
        return DeleteService(s.h) || GetLastError() == ERROR_SERVICE_MARKED_FOR_DELETE ||
               fail(err, "deleting the service");
    }

private:
    struct Handle
    {
        explicit Handle(SC_HANDLE handle)
            : h(handle)
        {}

        ~Handle()
        {
            if (h)
            {
                CloseServiceHandle(h);
            }
        }

        Handle(const Handle&) = delete;
        Handle& operator=(const Handle&) = delete;
        SC_HANDLE h;
    };

    static void stopAndWait(SC_HANDLE service)
    {
        SERVICE_STATUS_PROCESS st{};
        DWORD size = 0;
        const auto query = [&]
        {
            return QueryServiceStatusEx(service, SC_STATUS_PROCESS_INFO, reinterpret_cast<LPBYTE>(&st), sizeof st,
                                        &size);
        };

        if (!query() || st.dwCurrentState == SERVICE_STOPPED)
        {
            return;
        }

        const HANDLE process = st.dwProcessId ? OpenProcess(SYNCHRONIZE, FALSE, st.dwProcessId) : nullptr;
        SERVICE_STATUS ignored{};
        ControlService(service, SERVICE_CONTROL_STOP, &ignored);

        for (int i = 0; i < 60 && query() && st.dwCurrentState != SERVICE_STOPPED; ++i)
        {
            Sleep(500);
        }

        if (!process)
        {
            return;
        }

        WaitForSingleObject(process, 10000); // "stopped" is reported a moment before the process ends
        CloseHandle(process);
    }

    static bool fail(std::string* err, const char* what)
    {
        if (err)
        {
            *err = std::string(what) + " failed (Windows error " + std::to_string(GetLastError()) + ")";
        }

        return false;
    }
#else
    static std::optional<std::string> commandLine(const std::string&) { return std::nullopt; }

    static bool running(const std::string&) { return false; }

    static bool stop(const std::string&, std::string* err) { return remove({}, err); }

    static bool remove(const std::string&, std::string* err)
    {
        if (err)
        {
            *err = "not a Windows system";
        }

        return false;
    }
#endif
};

// The service's command line as CommandLineToArgvW reads it back: the program quoted when its path has a space, so
// "C:\Program Files\..." can never start "C:\Program.exe".
std::string windowsImagePath(std::vector<std::string> words)
{
    words[0] = SystemProbe::nativeSeparators(words[0]);
    return base::Process::windowsCommandLine(words);
}

// The account a Windows service runs as: LocalSystem unless the script names a less privileged built-in one (a server
// reachable from the network should). Elsewhere systemd and launchd run system services as root.
std::string windowsAccount(const std::string& account)
{
    static const std::pair<const char*, const char*> kAccounts[] =
    {
        {
            "",
            "LocalSystem"
        },
        {
            "localsystem",
            "LocalSystem"
        },
        {
            "localservice",
            "NT AUTHORITY\\LocalService"
        },
        {
            "networkservice",
            "NT AUTHORITY\\NetworkService"
        }
    };

    for (const auto& [key, sid] : kAccounts)
    {
        if (account == key)
        {
            return sid;
        }
    }

    return {};
}

// A service of that name exists: installing the same program again (an upgrade) changes it, and a failure later puts the
// old command back and starts it. One that runs another program is somebody else's and is left alone.
OpOutcome windowsServiceUpdate(OpEnv& env, const std::string& name, const std::string& old, const std::string& exe,
                               const std::string& start, const std::string& desc, const std::string& account)
{
    const auto words = base::Process::splitCommand(exe);
    // versions before this one registered the path without quotes
    const std::string program = words.empty() ? std::string() : Text::lower(words[0]),
                      was = Text::lower(Text::replaceAll(Text::replaceAll(old, "\"", ""), "/", "\\"));
    if (program.empty() || !(was == program || was.starts_with(program + " ")))
    {
        return OpOutcome::fail("a service named " + name + " already exists and runs " + old);
    }

    const bool ran = WindowsService::running(name);

    SystemRules::Commands undo
    {
        { "sc.exe", "config", name, "binPath=", old }
    };

    if (ran)
    {
        undo.push_back({ "sc.exe", "start", name });
    }

    if (!env.record("ServiceInstall", { name }, Undo::List
    {
        SystemCommand::undo(undo)
    }))
    {
        return env.abortOutcome();
    }

    std::string err;

    if (!WindowsService::stop(name, &err))
    {
        return OpOutcome::fail(err);
    }

    if (!SystemCommand::run("sc.exe",
                            {
                                "config", name, "binPath=", exe, "start=", start == "auto" ? "auto" : "demand",
                                "DisplayName=", desc, "obj=", account
                            },
                            &err))
    {
        return OpOutcome::fail(err);
    }

    env.done();
    env.logInstall("service", name, "system");
    return {};
}

OpOutcome windowsServiceInstall(OpEnv& env, const std::string& name, const std::vector<std::string>& words,
                                const std::string& start, const std::string& desc, const std::string& account)
{
    const std::string exe = windowsImagePath(words);

    if (const std::string why = Reg::needNativeOrSandbox(env); !why.empty())
    {
        return OpOutcome::fail(why);
    }

    if (!Reg::sandboxed(env))
    {
        // one that is there already was never made by this step, so undoing the step must not delete it
        if (const auto old = WindowsService::commandLine(name))
        {
            return windowsServiceUpdate(env, name, *old, exe, start, desc, account);
        }

        if (!env.record("ServiceInstall", { name },
                        Undo::List
                        {
                            Json().set("k", "service_remove").set("root", "").set("name", name)
                        }))
        {
            return env.abortOutcome();
        }

        std::string err;

        if (!SystemCommand::run("sc.exe",
                                {
                                    "create", name, "binPath=", exe, "start=", start == "auto" ? "auto" : "demand",
                                    "DisplayName=", desc, "obj=", account
                                },
                                &err))
        {
            return OpOutcome::fail(err);
        }

        // restarted when it fails, like the systemd unit's Restart=on-failure and launchd's KeepAlive: after 5 s, 30 s,
        // then every minute, the count reset after a day
        if (!SystemCommand::run(
                "sc.exe",
                { "failure", name, "reset=", "86400", "actions=", "restart/5000/restart/30000/restart/60000" }, &err))
        {
            env.warnings.push_back("ServiceInstall: " + name + " will not restart when it fails: " + err);
        }

        env.done();
        env.logInstall("service", name, "system");
        return {};
    }

    const std::string key = "HKLM\\SYSTEM\\CurrentControlSet\\Services\\" + name;
    OpOutcome out;

    if (!Reg::put(env, "ServiceInstall", key, "ImagePath", { "expand", exe }, &out))
    {
        return out;
    }

    if (!Reg::put(env, "ServiceInstall", key, "Start", { "dword", start == "auto" ? "2" : "3" }, &out))
    {
        return out;
    }

    if (!Reg::put(env, "ServiceInstall", key, "DisplayName", { "sz", desc }, &out))
    {
        return out;
    }

    if (!Reg::put(env, "ServiceInstall", key, "ObjectName", { "sz", account }, &out))
    {
        return out;
    }

    env.logInstall("service", name, "system");
    return {};
}

// Linux has no accounts like Windows' LocalService: systemd makes one for the service, and gives it /var/lib/<name> to keep things in.
std::string leastRights(const std::string& name)
{
    return "DynamicUser=yes\nStateDirectory=" + name + "\nStateDirectoryMode=0700\nUMask=0077\n";
}

std::string systemdUnit(const std::vector<std::string>& command, const std::string& desc, bool user,
                        const std::string& rights = {})
{
    std::vector<std::string> words;

    for (const std::string& w : command)
    {
        words.push_back(SystemRules::systemdArg(w));
    }

    return "[Unit]\nDescription=" + SystemRules::systemdText(desc) +
           "\n\n[Service]\nExecStart=" + Text::join(words, " ") + "\nRestart=on-failure\n" + rights +
           "\n[Install]\nWantedBy=" + (user ? "default.target" : "multi-user.target") + "\n";
}

SystemRules::Command systemctl(std::vector<std::string> args, bool user)
{
    if (user)
    {
        args.insert(args.begin(), "--user");
    }

    args.insert(args.begin(), "systemctl");
    return args;
}

// systemd reads the unit, and starts it with the computer. One that was there before stays switched on or off, as its owner has it.
OpOutcome linuxServiceAdopt(OpEnv& env, const std::string& name, bool user, bool first)
{
    Commands run{ systemctl({ "daemon-reload" }, user) }, undo;

    if (first)
    {
        run.push_back(systemctl({ "enable", name }, user));
        undo.push_back(systemctl({ "disable", name }, user));
    }

    if (Reg::sandboxed(env))
    {
        Svc::describe(env, run);
        return {};
    }

    if (!base::Fs::existsAny("/run/systemd/system"))
    {
        return {}; // an image that is being made, or another init
    }

    return Svc::runNative(env, "ServiceInstall", name, run, undo, true);
}

OpOutcome opServiceInstall(OpEnv& env, const OpArgs& a)
{
    const std::string& name = a.a[0];

    if (!Svc::validName(name))
    {
        return OpOutcome::fail("invalid service name '" + name + "'");
    }

    // The command's words; only the program is a path (relative ones are under $INSTDIR). Quote a program whose path
    // has spaces: "$INSTDIR\bin\app.exe" --flag.
    std::vector<std::string> command = base::Process::splitCommand(a.a[1]);

    if (command.empty())
    {
        return OpOutcome::fail("ServiceInstall: the command is empty");
    }

    command[0] = env.path(command[0]);
    const std::string start = a.flagValue("start").empty() ? "auto" : Text::lowerUnicode(a.flagValue("start"));

    if (start != "auto" && start != "manual")
    {
        return OpOutcome::fail("/start must be auto or manual");
    }

    const bool user = a.flag("user");
    const std::string desc = a.flagValue("desc").empty() ? name : a.flagValue("desc");

    if (SystemRules::hasControlChars(a.a[1]) || SystemRules::hasControlChars(desc))
    {
        return OpOutcome::fail("ServiceInstall: the command or description contains a control character");
    }

    if (env.os == "windows")
    {
        if (user)
        {
            return OpOutcome::fail("/user services do not exist on Windows");
        }

        const std::string account = windowsAccount(Text::lowerUnicode(a.flagValue("account")));

        if (account.empty())
        {
            return OpOutcome::fail("/account must be localsystem, localservice or networkservice");
        }

        return windowsServiceInstall(env, name, command, start, desc, account);
    }

    const Svc::Paths p = Svc::paths(env, name, user);
    const bool first = !base::Fs::existsAny(p.file);
    std::string text;

    if (env.os == "linux")
    {
        const bool least = !user && Text::lowerUnicode(a.flagValue("account")) == "localservice";
        text = systemdUnit(command, desc, user, least ? leastRights(name) : std::string());
    }
    else if (env.os == "haiku")
    {
        std::string why;
        text = SystemRules::haikuJob(name, command, start == "manual", &why);

        if (text.empty())
        {
            return OpOutcome::fail("ServiceInstall: " + why);
        }
    }
    else
    {
        std::string why;
        text = SystemRules::launchdPlist(
            name, command,
            { { "RunAtLoad", base::Plist::boolean(start == "auto") }, { "KeepAlive", base::Plist::boolean(true) } },
            &why);

        if (text.empty())
        {
            return OpOutcome::fail("ServiceInstall: " + why);
        }
    }

    OpOutcome r = JournaledFile::write(env, "ServiceInstall", p.file, text, 0644);
    if (!r.ok || r.crash)
    {
        return r;
    }

    env.logInstall("service", name, p.scope);

    if (env.os == "linux")
    {
        return linuxServiceAdopt(env, name, user, first && start == "auto");
    }

    return {};
}

OpOutcome windowsServiceRemove(OpEnv& env, const std::string& name)
{
    if (const std::string why = Reg::needNativeOrSandbox(env); !why.empty())
    {
        return OpOutcome::fail(why);
    }

    const std::string key = "HKLM\\SYSTEM\\CurrentControlSet\\Services\\" + name;
    std::string err;

    if (Reg::sandboxed(env))
    {
        Reg c;

        if (!c.open(env, &err))
        {
            return OpOutcome::fail(err);
        }

        if (!c.keyExists(key))
        {
            return {};
        }

        if (!env.record("ServiceRemove", { name }, c.treeUndo(key)))
        {
            return env.abortOutcome();
        }

        if (!c.removeTree(key, &err))
        {
            return OpOutcome::fail(err);
        }

        env.done();
        return {};
    }

    if (!env.record("ServiceRemove", { name }, {}, true))
    {
        return env.abortOutcome(); // not undoable
    }

    if (!WindowsService::remove(name, &err))
    {
        return OpOutcome::fail(err);
    }

    env.done();
    return {};
}

OpOutcome opServiceRemove(OpEnv& env, const OpArgs& a)
{
    const std::string& name = a.a[0];

    if (!Svc::validName(name))
    {
        return OpOutcome::fail("invalid service name '" + name + "'");
    }

    if (env.os == "windows")
    {
        return windowsServiceRemove(env, name);
    }

    return Svc::removeFile(env, "ServiceRemove", Svc::paths(env, name, a.flag("user")).file);
}

SystemRules::Command controlCommand(const OpEnv& env, const std::string& name, const std::string& verb, bool user)
{
    if (env.os == "windows")
    {
        return { "sc.exe", verb, name };
    }

    if (env.os == "haiku")
    {
        return { "launch_roster", verb, name };
    }

    if (env.os == "linux")
    {
        return user ? SystemRules::Command{ "systemctl", "--user", verb, name }
                    : SystemRules::Command{ "systemctl", verb, name };
    }

#ifndef _WIN32
    const std::string domain = user ? "gui/" + std::to_string(int(::getuid())) : "system";
#else
    const std::string domain = user ? "gui/0" : "system";
#endif

    if (verb == "start")
    {
        return { "launchctl", "bootstrap", domain, Svc::paths(env, name, user).file };
    }

    return { "launchctl", "bootout", domain + "/" + name };
}

// Stops it and waits, so its files can be replaced. If the install fails later, it runs again.
OpOutcome windowsServiceStop(OpEnv& env, const std::string& name)
{
    if (!WindowsService::running(name))
    {
        return {};
    }

    std::string err;

    if (!env.record("ServiceStop", { name }, Undo::List
    {
        SystemCommand::undo({ { "sc.exe", "start", name } })
    }))
    {
        return env.abortOutcome();
    }

    if (!WindowsService::stop(name, &err))
    {
        return OpOutcome::fail(err);
    }

    env.done();
    return {};
}

// The same with systemd, for one that runs.
OpOutcome linuxServiceStop(OpEnv& env, const std::string& name, bool user)
{
    std::string err;
    const auto ask = systemctl({ "is-active", "--quiet", name }, user);
    if (!SystemCommand::run(ask.front(), { ask.begin() + 1, ask.end() }, &err))
    {
        return {};
    }

    return Svc::runNative(env, "ServiceStop", name, { systemctl({ "stop", name }, user) },
                          { systemctl({ "daemon-reload" }, user), systemctl({ "start", name }, user) }, true);
}

// Starting/stopping touches the live system, so sandboxes only describe it. The action is irreversible.
OpOutcome serviceControl(OpEnv& env, const std::string& name, bool user, bool start)
{
    if (!Svc::validName(name))
    {
        return OpOutcome::fail("invalid service name '" + name + "'");
    }

    const std::string verb = start ? "start" : "stop";

    if (Reg::sandboxed(env))
    {
        env.note("(sandbox) would " + verb + " service " + name);
        return {};
    }

    if (env.os == "windows" && !start)
    {
        return windowsServiceStop(env, name);
    }

    if (env.os == "linux" && !start)
    {
        return linuxServiceStop(env, name, user);
    }

    const SystemRules::Command c = controlCommand(env, name, verb, user);

    if (!env.record(start ? "ServiceStart" : "ServiceStop", { name }, {}, true))
    {
        return env.abortOutcome();
    }

    std::string err;
    if (!SystemCommand::run(c.front(), { c.begin() + 1, c.end() }, &err))
    {
        // launch_daemon reads its jobs when Haiku starts: until then it does not know a new one
        if (env.os != "haiku" || !Text::contains(err, "Name not found"))
        {
            return OpOutcome::fail(err);
        }

        if (start)
        {
            env.warnings.push_back("the service " + name + " runs from the next restart of this computer");
        }
    }

    env.done();
    return {};
}

// ---------- firewall rules ----------
// Every rule/task leaves a small JSON record under <data>/Updraft/rules (journaled like any file, so rollback and
// uninstall are exact); on a real system the OS is configured as well, with a journaled undo command.

FirewallRule ruleFromJson(const Json& o)
{
    FirewallRule r;
    r.name = o["name"].asString();
    r.program = o["program"].asString();
    const double port = o["port"].asNumber(0); // QJsonValue::toInt: a whole number in range, else 0
    r.port = port == std::trunc(port) && port >= -2147483648.0 && port <= 2147483647.0 ? int(port) : 0;
    r.proto = o["proto"].isString() ? o["proto"].asString() : "tcp";
    return r;
}

std::string firewallFile(const OpEnv& env, const std::string& name)
{
    return Svc::rulesDir(env) + "/firewall-" + name + ".json";
}

// /port 1-65535 (decimal, surrounding blanks and a '+' allowed); 0 when absent.
bool portOf(const OpArgs& a, int* port)
{
    *port = 0;

    if (!a.flag("port"))
    {
        return true;
    }

    std::int64_t n = 0;

    if (!Text::toInt64(a.flagValue("port"), &n) || n < 1 || n > 65535)
    {
        return false;
    }

    *port = int(n);
    return true;
}

OpOutcome opFirewallAllow(OpEnv& env, const OpArgs& a)
{
    const std::string& name = a.a[0];

    if (!Svc::validName(name))
    {
        return OpOutcome::fail("invalid rule name '" + name + "'");
    }

    const std::string program = a.a.size() > 1 ? env.path(a.a[1]) : std::string();
    const std::string proto = a.flagValue("proto").empty() ? "tcp" : Text::lowerUnicode(a.flagValue("proto"));

    if (proto != "tcp" && proto != "udp")
    {
        return OpOutcome::fail("/proto must be tcp or udp");
    }

    int port = 0;

    if (!portOf(a, &port))
    {
        return OpOutcome::fail("/port must be 1-65535");
    }

    if (program.empty() && port == 0)
    {
        return OpOutcome::fail("FirewallAllow needs a program or /port");
    }

    if (const std::string why = Reg::needNativeOrSandbox(env); !why.empty())
    {
        return OpOutcome::fail(why);
    }

    const FirewallRule r
    {
        name,
        program,
        port,
        proto
    };

    Json rec = Json::Object{};
    rec.set("name", name).set("program", program).set("port", double(port)).set("proto", proto).set("os", env.os);

    OpOutcome w = JournaledFile::write(env, "FirewallAllow", firewallFile(env, name), Svc::record(rec), 0644);
    if (!w.ok)
    {
        return w;
    }

    std::string note;
    const Commands add = SystemRules::firewallAdd(env.os, r, &note);

    if (!note.empty())
    {
        env.warnings.push_back(note);
    }

    if (Reg::sandboxed(env))
    {
        Svc::describe(env, add);
    }
    else if (OpOutcome n =
                 Svc::runNative(env, "FirewallAllow", name, add, SystemRules::firewallRemove(env.os, r), true);
             !n.ok)
    {
        return n;
    }

    env.logInstall("firewall", name, rec.dump());
    return {};
}

OpOutcome opFirewallRemove(OpEnv& env, const OpArgs& a)
{
    const std::string& name = a.a[0];

    if (!Svc::validName(name))
    {
        return OpOutcome::fail("invalid rule name '" + name + "'");
    }

    if (const std::string why = Reg::needNativeOrSandbox(env); !why.empty())
    {
        return OpOutcome::fail(why);
    }

    const std::string file = firewallFile(env, name);
    FirewallRule r;
    r.name = name;

    if (const auto text = base::Fs::readFile(file, 1 << 20))
    {
        r = ruleFromJson(Svc::parseObject(*text));
    }

    if (!Reg::sandboxed(env))
    {
        if (OpOutcome n =
                Svc::runNative(env, "FirewallRemove", name, SystemRules::firewallRemove(env.os, r), {}, false);
            !n.ok)
        {
            return n;
        }
    }

    return Svc::removeFile(env, "FirewallRemove", file);
}

// ---------- scheduled tasks ----------

struct TaskFiles
{
    std::string service; // linux: .service, macos: .plist, windows: ""
    std::string timer;   // linux only
};

TaskFiles taskFiles(const OpEnv& env, const std::string& name, bool user)
{
    TaskFiles f;
    f.service = Svc::paths(env, name, user).file;

    if (env.os == "linux")
    {
        f.timer = f.service.substr(0, f.service.size() - 8) + ".timer"; // ".service"
    }

    return f;
}

Commands systemctl(bool user, std::initializer_list<std::string> words)
{
    SystemRules::Command c
    {
        "systemctl"
    };

    if (user)
    {
        c.push_back("--user");
    }

    c.insert(c.end(), words);
    return { c };
}

Commands taskActivate(const std::string& os, const std::string& name, bool user, const TaskFiles& f)
{
    if (os == "windows")
    {
        return {}; // schtasks /Create is the activation (see opScheduledTask)
    }

    if (os == "macos")
    {
        return { { "launchctl", "load", "-w", f.service } };
    }

    Commands c = systemctl(user, { "daemon-reload" });
    const Commands enable = systemctl(user, { "enable", "--now", name + ".timer" });
    c.insert(c.end(), enable.begin(), enable.end());
    return c;
}

Commands taskDeactivate(const std::string& os, const std::string& name, bool user, const TaskFiles& f)
{
    if (os == "windows")
    {
        return SystemRules::windowsTaskDelete(name);
    }

    if (os == "macos")
    {
        return { { "launchctl", "unload", "-w", f.service } };
    }

    return systemctl(user, { "disable", "--now", name + ".timer" });
}

// The unit files (Linux) or plist (macOS) that describe the task.
OpOutcome writeTaskFiles(OpEnv& env, const TaskDef& t, const TaskFiles& f)
{
    if (env.os == "linux")
    {
        OpOutcome w = JournaledFile::write(env, "ScheduledTask", f.service, SystemRules::systemdTaskService(t), 0644);
        if (!w.ok)
        {
            return w;
        }

        return JournaledFile::write(env, "ScheduledTask", f.timer, SystemRules::systemdTaskTimer(t), 0644);
    }

    if (env.os != "macos")
    {
        return {};
    }

    std::string why;
    const std::string text = SystemRules::launchdTaskPlist(t, &why);

    if (text.empty())
    {
        return OpOutcome::fail("ScheduledTask: " + why);
    }

    return JournaledFile::write(env, "ScheduledTask", f.service, text, 0644);
}

OpOutcome taskDef(const OpArgs& a, const std::string& command, TaskDef* t)
{
    const std::string args = a.flagValue("args");
    const std::string trigger = a.flag("trigger") ? Text::lowerUnicode(a.flagValue("trigger")) : "logon";

    if (trigger != "logon" && trigger != "boot" && trigger != "daily")
    {
        return OpOutcome::fail("/trigger must be logon, boot or daily");
    }

    const std::string at = a.flag("at") ? a.flagValue("at") : "03:00";

    if (!SystemRules::validTime(at))
    {
        return OpOutcome::fail("/at must be HH:MM");
    }

    if (SystemRules::hasControlChars(command) || SystemRules::hasControlChars(args))
    {
        return OpOutcome::fail("ScheduledTask: the command contains a control character");
    }

    *t = TaskDef
    {
        a.a[0],
        command,
        args,
        trigger,
        at,
        a.flag("user")
    };

    return {};
}

OpOutcome opScheduledTask(OpEnv& env, const OpArgs& a)
{
    const std::string& name = a.a[0];

    if (!Svc::validName(name))
    {
        return OpOutcome::fail("invalid task name '" + name + "'");
    }

    TaskDef t;

    if (OpOutcome o = taskDef(a, env.path(a.a[1]), &t); !o.ok)
    {
        return o;
    }

    if (env.os == "haiku")
    {
        return OpOutcome::fail("Haiku has no scheduled tasks");
    }

    if (const std::string why = Reg::needNativeOrSandbox(env); !why.empty())
    {
        return OpOutcome::fail(why);
    }

    Json rec = Json::Object{};
    rec.set("name", name)
        .set("command", t.command)
        .set("args", t.args)
        .set("trigger", t.trigger)
        .set("at", t.at)
        .set("user", t.user)
        .set("os", env.os);
    OpOutcome w = JournaledFile::write(env, "ScheduledTask", Svc::rulesDir(env) + "/task-" + name + ".json",
                                       Svc::record(rec), 0644);

    if (!w.ok)
    {
        return w;
    }

    const TaskFiles f = taskFiles(env, name, t.user);

    if (w = writeTaskFiles(env, t, f); !w.ok)
    {
        return w;
    }

    const Commands on = env.os == "windows" ? SystemRules::windowsTaskCreate(t) : taskActivate(env.os, name, t.user, f);
    if (Reg::sandboxed(env))
    {
        Svc::describe(env, on);
    }
    else if (OpOutcome n =
                 Svc::runNative(env, "ScheduledTask", name, on, taskDeactivate(env.os, name, t.user, f), true);
             !n.ok)
    {
        return n;
    }

    Json meta = Json::Object{};
    meta.set("os", env.os).set("user", t.user).set("file", f.service);
    env.logInstall("task", name, meta.dump());
    return {};
}

OpOutcome opScheduledTaskRemove(OpEnv& env, const OpArgs& a)
{
    const std::string& name = a.a[0];
    const bool user = a.flag("user");

    if (!Svc::validName(name))
    {
        return OpOutcome::fail("invalid task name '" + name + "'");
    }

    if (const std::string why = Reg::needNativeOrSandbox(env); !why.empty())
    {
        return OpOutcome::fail(why);
    }

    const TaskFiles f = taskFiles(env, name, user);

    if (!Reg::sandboxed(env))
    {
        if (OpOutcome n =
                Svc::runNative(env, "ScheduledTaskRemove", name, taskDeactivate(env.os, name, user, f), {}, false);
            !n.ok)
        {
            return n;
        }
    }

    for (const std::string& p : { f.timer, f.service, Svc::rulesDir(env) + "/task-" + name + ".json" })
    {
        if (p.empty())
        {
            continue;
        }

        if (OpOutcome o = Svc::removeFile(env, "ScheduledTaskRemove", p); !o.ok || o.crash)
        {
            return o;
        }
    }

    return {};
}

// ---------- uninstall replayers ----------

using Warnings = std::vector<std::string>;

void replayService(OpEnv& env, const InstallLogEntry& e, Warnings& warnings, bool&)
{
    if (!Svc::liveSystem(env))
    {
        return; // best effort: stop a live service before its files go
    }

    if (env.os == "windows")
    { // no unit file to remove: the service itself has to be deleted
        std::string err;
        if (Svc::validName(e.target) && !WindowsService::remove(e.target, &err))
        {
            warnings.push_back("could not remove service " + e.target + ": " + err);
        }

        return;
    }

    const bool user = e.meta == "user";
    const OpOutcome r = env.os == "linux" && Svc::validName(e.target)
                            ? Svc::runNative(env, "Uninstall", e.target,
                                             { systemctl({ "disable", "--now", e.target }, user) }, {}, false)
                            : serviceControl(env, e.target, user, false);
    if (!r.ok)
    {
        warnings.push_back("could not stop service " + e.target + ": " + r.error);
    }
}

void replayFirewall(OpEnv& env, const InstallLogEntry& e, Warnings& warnings, bool&)
{
    if (!Svc::liveSystem(env))
    {
        return; // the record file itself is removed as a normal file
    }

    const Commands off = SystemRules::firewallRemove(env.os, ruleFromJson(Svc::parseObject(e.meta)));
    const OpOutcome r = Svc::runNative(env, "Uninstall", e.target, off, {}, false);
    if (!r.ok)
    {
        warnings.push_back("could not remove firewall rule " + e.target + ": " + r.error);
    }
}

void replayTask(OpEnv& env, const InstallLogEntry& e, Warnings& warnings, bool&)
{
    if (!Svc::liveSystem(env))
    {
        return;
    }

    const Json m = Svc::parseObject(e.meta);
    TaskFiles f;
    f.service = m["file"].asString();

    const OpOutcome r =
        Svc::runNative(env, "Uninstall", e.target, taskDeactivate(env.os, e.target, m["user"].asBool(), f), {}, false);
    if (!r.ok)
    {
        warnings.push_back("could not deactivate task " + e.target + ": " + r.error);
    }
}

} // namespace

void registerServiceOps(OpRegistry& m)
{
    m.add("serviceinstall", opServiceInstall);
    m.add("serviceremove", opServiceRemove);
    m.add("servicestart",
          [](OpEnv& e, const OpArgs& a)
          {
              return serviceControl(e, a.a[0], a.flag("user"), true);
          });
    m.add("servicestop",
          [](OpEnv& e, const OpArgs& a)
          {
              return serviceControl(e, a.a[0], a.flag("user"), false);
          });
    m.add("firewallallow", opFirewallAllow);
    m.add("firewallremove", opFirewallRemove);
    m.add("scheduledtask", opScheduledTask);
    m.add("scheduledtaskremove", opScheduledTaskRemove);
    registerLogReplayer("service", replayService);
    registerLogReplayer("firewall", replayFirewall);
    registerLogReplayer("task", replayTask);
}

} // namespace updraft::uds
