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

#include <algorithm>
#include <cmath>

#ifndef _WIN32
#include <unistd.h>
#endif

namespace updraft::uds {

using base::Json;
using base::Text;
using Commands = SystemRules::Commands;

namespace {

// Names, paths and command runs shared by the three families.
class Svc {
public:
    struct Paths {
        std::string file;    // unit / plist ("" on Windows)
        std::string scope;   // "user" | "system"
    };

    static Paths paths(const OpEnv &env, const std::string &name, bool user)
    {
        Paths p;
        p.scope = user ? "user" : "system";
        if (env.os == "linux")
            p.file = user ? env.sys.home + "/.config/systemd/user/" + name + ".service" : env.sys.sysRoot + "/etc/systemd/system/" + name + ".service";
        else if (env.os == "macos")
            p.file = user ? env.sys.home + "/Library/LaunchAgents/" + name + ".plist" : env.sys.sysRoot + "/Library/LaunchDaemons/" + name + ".plist";
        return p;
    }

    // [A-Za-z0-9][A-Za-z0-9._@-]{0,127}
    static bool validName(const std::string &n)
    {
        const auto alnum = [](char c) { return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9'); };
        if (n.empty() || n.size() > 128 || !alnum(n[0])) return false;
        return std::all_of(n.begin(), n.end(), [&](char c) { return alnum(c) || c == '.' || c == '_' || c == '@' || c == '-'; });
    }

    // Where firewall and task records live: <data>/Updraft/rules.
    static std::string rulesDir(const OpEnv &env)
    {
        return (env.sys.localAppData.empty() ? env.sys.home + "/.local/share" : env.sys.localAppData) + "/Updraft/rules";
    }

    // A record file as Qt's indented JSON wrote it.
    static std::string record(const Json &o) { return o.dump(4) + "\n"; }

    static Json parseObject(const std::string &text)
    {
        const auto doc = Json::parse(text);
        return doc && doc->isObject() ? *doc : Json(Json::Object{});
    }

    // Runs OS commands under a journal row whose undo is `undoCmds` (empty + !reversible = irreversible).
    static OpOutcome runNative(OpEnv &env, const std::string &op, const std::string &name, const Commands &cmds, const Commands &undoCmds, bool reversible)
    {
        if (cmds.empty()) return {};
        if (!env.record(op, {name}, undoCmds.empty() ? Undo::List{} : Undo::List{SystemCommand::undo(undoCmds)}, !reversible)) return env.abortOutcome();
        for (const SystemRules::Command &c : cmds) {
            std::string err;
            if (!SystemCommand::run(c.front(), {c.begin() + 1, c.end()}, &err)) return OpOutcome::fail(err);
        }
        env.done();
        return {};
    }

    // Sandboxes only describe the commands.
    static void describe(OpEnv &env, const Commands &cmds)
    {
        for (const SystemRules::Command &c : cmds) env.note("(sandbox) would run: " + Text::join(c, " "));
    }

    static OpOutcome removeFile(OpEnv &env, const std::string &op, const std::string &path)
    {
        OpOutcome crash;
        std::string err;
        if (!removePathJournaled(env, op, path, &err, &crash)) return crash.crash ? crash : OpOutcome::fail(err);
        return {};
    }

    static bool liveSystem(const OpEnv &env) { return !Reg::sandboxed(env) && !(env.os == "windows" && !kWindowsNative); }
};

// ---------- services ----------

OpOutcome windowsServiceInstall(OpEnv &env, const std::string &name, const std::string &exe, const std::string &start, const std::string &desc)
{
    if (const std::string why = Reg::needNativeOrSandbox(env); !why.empty()) return OpOutcome::fail(why);
    if (!Reg::sandboxed(env)) {
        if (!env.record("ServiceInstall", {name}, Undo::List{Json().set("k", "service_remove").set("root", "").set("name", name)})) return env.abortOutcome();
        std::string err;
        if (!SystemCommand::run("sc.exe", {"create", name, "binPath=", SystemProbe::nativeSeparators(exe), "start=", start == "auto" ? "auto" : "demand", "DisplayName=", desc}, &err))
            return OpOutcome::fail(err);
        env.done();
        env.logInstall("service", name, "system");
        return {};
    }
    const std::string key = "HKLM\\SYSTEM\\CurrentControlSet\\Services\\" + name;
    OpOutcome out;
    if (!Reg::put(env, "ServiceInstall", key, "ImagePath", {"expand", exe}, &out)) return out;
    if (!Reg::put(env, "ServiceInstall", key, "Start", {"dword", start == "auto" ? "2" : "3"}, &out)) return out;
    if (!Reg::put(env, "ServiceInstall", key, "DisplayName", {"sz", desc}, &out)) return out;
    env.logInstall("service", name, "system");
    return {};
}

std::string systemdUnit(const std::string &exe, const std::string &desc, bool user)
{
    std::vector<std::string> words;
    for (const std::string &w : base::Process::splitCommand(exe)) words.push_back(SystemRules::systemdArg(w));
    return "[Unit]\nDescription=" + SystemRules::systemdText(desc) + "\n\n[Service]\nExecStart=" + Text::join(words, " ") +
           "\nRestart=on-failure\n\n[Install]\nWantedBy=" + (user ? "default.target" : "multi-user.target") + "\n";
}

OpOutcome opServiceInstall(OpEnv &env, const OpArgs &a)
{
    const std::string &name = a.a[0];
    if (!Svc::validName(name)) return OpOutcome::fail("invalid service name '" + name + "'");
    const std::string exe = env.path(a.a[1]);
    const std::string start = a.flagValue("start").empty() ? "auto" : Text::lowerUnicode(a.flagValue("start"));
    if (start != "auto" && start != "manual") return OpOutcome::fail("/start must be auto or manual");
    const bool user = a.flag("user");
    const std::string desc = a.flagValue("desc").empty() ? name : a.flagValue("desc");
    if (SystemRules::hasControlChars(exe) || SystemRules::hasControlChars(desc))
        return OpOutcome::fail("ServiceInstall: the command or description contains a control character");
    if (env.os == "windows") {
        if (user) return OpOutcome::fail("/user services do not exist on Windows");
        return windowsServiceInstall(env, name, exe, start, desc);
    }
    const Svc::Paths p = Svc::paths(env, name, user);
    std::string text;
    if (env.os == "linux") {
        text = systemdUnit(exe, desc, user);
    } else {
        std::string why;
        text = SystemRules::launchdPlist(name, base::Process::splitCommand(exe),
                                         {{"RunAtLoad", base::Plist::boolean(start == "auto")}, {"KeepAlive", base::Plist::boolean(true)}}, &why);
        if (text.empty()) return OpOutcome::fail("ServiceInstall: " + why);
    }
    OpOutcome r = JournaledFile::write(env, "ServiceInstall", p.file, text, 0644);
    if (!r.ok || r.crash) return r;
    env.logInstall("service", name, p.scope);
    return {};
}

OpOutcome windowsServiceRemove(OpEnv &env, const std::string &name)
{
    if (const std::string why = Reg::needNativeOrSandbox(env); !why.empty()) return OpOutcome::fail(why);
    const std::string key = "HKLM\\SYSTEM\\CurrentControlSet\\Services\\" + name;
    std::string err;
    if (Reg::sandboxed(env)) {
        Reg c;
        if (!c.open(env, &err)) return OpOutcome::fail(err);
        if (!c.keyExists(key)) return {};
        if (!env.record("ServiceRemove", {name}, c.treeUndo(key))) return env.abortOutcome();
        if (!c.removeTree(key, &err)) return OpOutcome::fail(err);
        env.done();
        return {};
    }
    if (!env.record("ServiceRemove", {name}, {}, true)) return env.abortOutcome();   // not undoable
    SystemCommand::run("sc.exe", {"stop", name}, &err);
    if (!SystemCommand::run("sc.exe", {"delete", name}, &err)) return OpOutcome::fail(err);
    env.done();
    return {};
}

OpOutcome opServiceRemove(OpEnv &env, const OpArgs &a)
{
    const std::string &name = a.a[0];
    if (!Svc::validName(name)) return OpOutcome::fail("invalid service name '" + name + "'");
    if (env.os == "windows") return windowsServiceRemove(env, name);
    return Svc::removeFile(env, "ServiceRemove", Svc::paths(env, name, a.flag("user")).file);
}

SystemRules::Command controlCommand(const OpEnv &env, const std::string &name, const std::string &verb, bool user)
{
    if (env.os == "windows") return {"sc.exe", verb, name};
    if (env.os == "linux") return user ? SystemRules::Command{"systemctl", "--user", verb, name} : SystemRules::Command{"systemctl", verb, name};
#ifndef _WIN32
    const std::string domain = user ? "gui/" + std::to_string(int(::getuid())) : "system";
#else
    const std::string domain = user ? "gui/0" : "system";
#endif
    if (verb == "start") return {"launchctl", "bootstrap", domain, Svc::paths(env, name, user).file};
    return {"launchctl", "bootout", domain + "/" + name};
}

// Starting/stopping touches the live system, so sandboxes only describe it. The action is irreversible.
OpOutcome serviceControl(OpEnv &env, const std::string &name, bool user, bool start)
{
    if (!Svc::validName(name)) return OpOutcome::fail("invalid service name '" + name + "'");
    const std::string verb = start ? "start" : "stop";
    if (Reg::sandboxed(env)) { env.note("(sandbox) would " + verb + " service " + name); return {}; }
    const SystemRules::Command c = controlCommand(env, name, verb, user);
    if (!env.record(start ? "ServiceStart" : "ServiceStop", {name}, {}, true)) return env.abortOutcome();
    std::string err;
    if (!SystemCommand::run(c.front(), {c.begin() + 1, c.end()}, &err)) return OpOutcome::fail(err);
    env.done();
    return {};
}

// ---------- firewall rules ----------
// Every rule/task leaves a small JSON record under <data>/Updraft/rules (journaled like any file, so rollback and
// uninstall are exact); on a real system the OS is configured as well, with a journaled undo command.

FirewallRule ruleFromJson(const Json &o)
{
    FirewallRule r;
    r.name = o["name"].asString();
    r.program = o["program"].asString();
    const double port = o["port"].asNumber(0);   // QJsonValue::toInt: a whole number in range, else 0
    r.port = port == std::trunc(port) && port >= -2147483648.0 && port <= 2147483647.0 ? int(port) : 0;
    r.proto = o["proto"].isString() ? o["proto"].asString() : "tcp";
    return r;
}

std::string firewallFile(const OpEnv &env, const std::string &name) { return Svc::rulesDir(env) + "/firewall-" + name + ".json"; }

// /port 1-65535 (decimal, surrounding blanks and a '+' allowed); 0 when absent.
bool portOf(const OpArgs &a, int *port)
{
    *port = 0;
    if (!a.flag("port")) return true;
    std::int64_t n = 0;
    if (!Text::toInt64(a.flagValue("port"), &n) || n < 1 || n > 65535) return false;
    *port = int(n);
    return true;
}

OpOutcome opFirewallAllow(OpEnv &env, const OpArgs &a)
{
    const std::string &name = a.a[0];
    if (!Svc::validName(name)) return OpOutcome::fail("invalid rule name '" + name + "'");
    const std::string program = a.a.size() > 1 ? env.path(a.a[1]) : std::string();
    const std::string proto = a.flagValue("proto").empty() ? "tcp" : Text::lowerUnicode(a.flagValue("proto"));
    if (proto != "tcp" && proto != "udp") return OpOutcome::fail("/proto must be tcp or udp");
    int port = 0;
    if (!portOf(a, &port)) return OpOutcome::fail("/port must be 1-65535");
    if (program.empty() && port == 0) return OpOutcome::fail("FirewallAllow needs a program or /port");
    if (const std::string why = Reg::needNativeOrSandbox(env); !why.empty()) return OpOutcome::fail(why);
    const FirewallRule r{name, program, port, proto};
    Json rec = Json::Object{};
    rec.set("name", name).set("program", program).set("port", double(port)).set("proto", proto).set("os", env.os);
    OpOutcome w = JournaledFile::write(env, "FirewallAllow", firewallFile(env, name), Svc::record(rec), 0644);
    if (!w.ok) return w;
    std::string note;
    const Commands add = SystemRules::firewallAdd(env.os, r, &note);
    if (!note.empty()) env.warnings.push_back(note);
    if (Reg::sandboxed(env)) Svc::describe(env, add);
    else if (OpOutcome n = Svc::runNative(env, "FirewallAllow", name, add, SystemRules::firewallRemove(env.os, r), true); !n.ok) return n;
    env.logInstall("firewall", name, rec.dump());
    return {};
}

OpOutcome opFirewallRemove(OpEnv &env, const OpArgs &a)
{
    const std::string &name = a.a[0];
    if (!Svc::validName(name)) return OpOutcome::fail("invalid rule name '" + name + "'");
    if (const std::string why = Reg::needNativeOrSandbox(env); !why.empty()) return OpOutcome::fail(why);
    const std::string file = firewallFile(env, name);
    FirewallRule r;
    r.name = name;
    if (const auto text = base::Fs::readFile(file, 1 << 20)) r = ruleFromJson(Svc::parseObject(*text));
    if (!Reg::sandboxed(env))
        if (OpOutcome n = Svc::runNative(env, "FirewallRemove", name, SystemRules::firewallRemove(env.os, r), {}, false); !n.ok) return n;
    return Svc::removeFile(env, "FirewallRemove", file);
}

// ---------- scheduled tasks ----------

struct TaskFiles {
    std::string service;   // linux: .service, macos: .plist, windows: ""
    std::string timer;     // linux only
};

TaskFiles taskFiles(const OpEnv &env, const std::string &name, bool user)
{
    TaskFiles f;
    f.service = Svc::paths(env, name, user).file;
    if (env.os == "linux") f.timer = f.service.substr(0, f.service.size() - 8) + ".timer";   // ".service"
    return f;
}

Commands systemctl(bool user, std::initializer_list<std::string> words)
{
    SystemRules::Command c{"systemctl"};
    if (user) c.push_back("--user");
    c.insert(c.end(), words);
    return {c};
}

Commands taskActivate(const std::string &os, const std::string &name, bool user, const TaskFiles &f)
{
    if (os == "windows") return {};   // schtasks /Create is the activation (see opScheduledTask)
    if (os == "macos") return {{"launchctl", "load", "-w", f.service}};
    Commands c = systemctl(user, {"daemon-reload"});
    const Commands enable = systemctl(user, {"enable", "--now", name + ".timer"});
    c.insert(c.end(), enable.begin(), enable.end());
    return c;
}

Commands taskDeactivate(const std::string &os, const std::string &name, bool user, const TaskFiles &f)
{
    if (os == "windows") return SystemRules::windowsTaskDelete(name);
    if (os == "macos") return {{"launchctl", "unload", "-w", f.service}};
    return systemctl(user, {"disable", "--now", name + ".timer"});
}

// The unit files (Linux) or plist (macOS) that describe the task.
OpOutcome writeTaskFiles(OpEnv &env, const TaskDef &t, const TaskFiles &f)
{
    if (env.os == "linux") {
        OpOutcome w = JournaledFile::write(env, "ScheduledTask", f.service, SystemRules::systemdTaskService(t), 0644);
        if (!w.ok) return w;
        return JournaledFile::write(env, "ScheduledTask", f.timer, SystemRules::systemdTaskTimer(t), 0644);
    }
    if (env.os != "macos") return {};
    std::string why;
    const std::string text = SystemRules::launchdTaskPlist(t, &why);
    if (text.empty()) return OpOutcome::fail("ScheduledTask: " + why);
    return JournaledFile::write(env, "ScheduledTask", f.service, text, 0644);
}

OpOutcome taskDef(const OpArgs &a, const std::string &command, TaskDef *t)
{
    const std::string args = a.flagValue("args");
    const std::string trigger = a.flag("trigger") ? Text::lowerUnicode(a.flagValue("trigger")) : "logon";
    if (trigger != "logon" && trigger != "boot" && trigger != "daily") return OpOutcome::fail("/trigger must be logon, boot or daily");
    const std::string at = a.flag("at") ? a.flagValue("at") : "03:00";
    if (!SystemRules::validTime(at)) return OpOutcome::fail("/at must be HH:MM");
    if (SystemRules::hasControlChars(command) || SystemRules::hasControlChars(args)) return OpOutcome::fail("ScheduledTask: the command contains a control character");
    *t = TaskDef{a.a[0], command, args, trigger, at, a.flag("user")};
    return {};
}

OpOutcome opScheduledTask(OpEnv &env, const OpArgs &a)
{
    const std::string &name = a.a[0];
    if (!Svc::validName(name)) return OpOutcome::fail("invalid task name '" + name + "'");
    TaskDef t;
    if (OpOutcome o = taskDef(a, env.path(a.a[1]), &t); !o.ok) return o;
    if (const std::string why = Reg::needNativeOrSandbox(env); !why.empty()) return OpOutcome::fail(why);
    Json rec = Json::Object{};
    rec.set("name", name).set("command", t.command).set("args", t.args).set("trigger", t.trigger).set("at", t.at).set("user", t.user).set("os", env.os);
    OpOutcome w = JournaledFile::write(env, "ScheduledTask", Svc::rulesDir(env) + "/task-" + name + ".json", Svc::record(rec), 0644);
    if (!w.ok) return w;
    const TaskFiles f = taskFiles(env, name, t.user);
    if (w = writeTaskFiles(env, t, f); !w.ok) return w;
    const Commands on = env.os == "windows" ? SystemRules::windowsTaskCreate(t) : taskActivate(env.os, name, t.user, f);
    if (Reg::sandboxed(env)) Svc::describe(env, on);
    else if (OpOutcome n = Svc::runNative(env, "ScheduledTask", name, on, taskDeactivate(env.os, name, t.user, f), true); !n.ok) return n;
    Json meta = Json::Object{};
    meta.set("os", env.os).set("user", t.user).set("file", f.service);
    env.logInstall("task", name, meta.dump());
    return {};
}

OpOutcome opScheduledTaskRemove(OpEnv &env, const OpArgs &a)
{
    const std::string &name = a.a[0];
    const bool user = a.flag("user");
    if (!Svc::validName(name)) return OpOutcome::fail("invalid task name '" + name + "'");
    if (const std::string why = Reg::needNativeOrSandbox(env); !why.empty()) return OpOutcome::fail(why);
    const TaskFiles f = taskFiles(env, name, user);
    if (!Reg::sandboxed(env))
        if (OpOutcome n = Svc::runNative(env, "ScheduledTaskRemove", name, taskDeactivate(env.os, name, user, f), {}, false); !n.ok) return n;
    for (const std::string &p : {f.timer, f.service, Svc::rulesDir(env) + "/task-" + name + ".json"}) {
        if (p.empty()) continue;
        if (OpOutcome o = Svc::removeFile(env, "ScheduledTaskRemove", p); !o.ok || o.crash) return o;
    }
    return {};
}

// ---------- uninstall replayers ----------

using Warnings = std::vector<std::string>;

void replayService(OpEnv &env, const InstallLogEntry &e, Warnings &warnings, bool &)
{
    if (!Svc::liveSystem(env)) return;   // best effort: stop a live service before its files go
    const OpOutcome r = serviceControl(env, e.target, e.meta == "user", false);
    if (!r.ok) warnings.push_back("could not stop service " + e.target + ": " + r.error);
}

void replayFirewall(OpEnv &env, const InstallLogEntry &e, Warnings &warnings, bool &)
{
    if (!Svc::liveSystem(env)) return;   // the record file itself is removed as a normal file
    const Commands off = SystemRules::firewallRemove(env.os, ruleFromJson(Svc::parseObject(e.meta)));
    const OpOutcome r = Svc::runNative(env, "Uninstall", e.target, off, {}, false);
    if (!r.ok) warnings.push_back("could not remove firewall rule " + e.target + ": " + r.error);
}

void replayTask(OpEnv &env, const InstallLogEntry &e, Warnings &warnings, bool &)
{
    if (!Svc::liveSystem(env)) return;
    const Json m = Svc::parseObject(e.meta);
    TaskFiles f;
    f.service = m["file"].asString();
    const OpOutcome r = Svc::runNative(env, "Uninstall", e.target, taskDeactivate(env.os, e.target, m["user"].asBool(), f), {}, false);
    if (!r.ok) warnings.push_back("could not deactivate task " + e.target + ": " + r.error);
}

} // namespace

void registerServiceOps(OpRegistry &m)
{
    m.add("serviceinstall", opServiceInstall);
    m.add("serviceremove", opServiceRemove);
    m.add("servicestart", [](OpEnv &e, const OpArgs &a) { return serviceControl(e, a.a[0], a.flag("user"), true); });
    m.add("servicestop", [](OpEnv &e, const OpArgs &a) { return serviceControl(e, a.a[0], a.flag("user"), false); });
    m.add("firewallallow", opFirewallAllow);
    m.add("firewallremove", opFirewallRemove);
    m.add("scheduledtask", opScheduledTask);
    m.add("scheduledtaskremove", opScheduledTaskRemove);
    registerLogReplayer("service", replayService);
    registerLogReplayer("firewall", replayFirewall);
    registerLogReplayer("task", replayTask);
}

} // namespace updraft::uds
