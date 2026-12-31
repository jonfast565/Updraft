#include "Daemon.h"

#include "KeepUpdatedCommand.h"
#include "ProtectDnsmasqCommand.h"
#include "ProxmoxSetupCommand.h"
#include "updraft/agent/AgentService.h"
#include "updraft/agent/CentralSettings.h"
#include "updraft/agent/Enrollment.h"
#include "updraft/agent/OwnFile.h"
#include "updraft/agent/SettingChoices.h"
#include "updraft/agent/StatePrep.h"
#include "updraft/agent_config/AgentConfig.h"
#include "updraft/agent_work/PackageRunner.h"
#include "updraft/base/CommandLine.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Platform.h"
#include "updraft/base/Process.h"
#include "updraft/base/ServiceLog.h"
#include "updraft/base/TrustedPath.h"
#include "updraft/desk_net/RelayLink.h"
#include "updraft/io/EventLoop.h"
#include "updraft/io/Metered.h"
#include "updraft/io/ScopedHttpClient.h"
#include "updraft/io/SystemProxy.h"
#include "updraft/io_curl/CurlHttpClient.h"
#include "updraft/machine_care/ServiceSpec.h"
#include "updraft/machine_care/ServiceUnit.h"
#include "updraft/os_packages/PackageHolds.h"
#if defined(UPDRAFT_WINDOWS_SUPPORT) && defined(_WIN32)
#include "ServiceWin.h"
#endif

#include <chrono>
#include <csignal>
#include <functional>
#include <iostream>
#include <utility>
#if defined(UPDRAFT_WINDOWS_SUPPORT) && defined(_WIN32)
#define UPDRAFTD_SCM 1
#endif
#ifndef _WIN32
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

using namespace updraft;
using namespace updraft::agent;

base::CommandLine Daemon::commandLine()
{
    base::CommandLine line("updraftd", "Updraft update agent");

    line.sayVersion();
    line.positionals(
        0, 1,
        "[install-service | uninstall-service | restart-service | keep-updated | enroll | fingerprint | held-packages | prepare-state | settings-apply | setting-choices | proxmox-setup | protect-dnsmasq]");
    line.add({ "config", "file", "Agent configuration (JSON); default: " + base::AppPaths::configFile(Scope::System) })
        .add({ "foreground", "", "Run in the foreground (default; for launchd/systemd/dev)" })
        .add({ "daemonize", "", "Detach from the terminal (POSIX; for systems without a service manager)" })
        .add({ "pidfile", "file", "Write the daemon's pid here (with --daemonize)" })
        .add({ "user", "", "Per-user scope" })
        .add({ "system", "", "Machine-wide scope (default)" })
        .add({ "service", "", "Run under the Windows Service Control Manager" })
        .add({ "state-dir", "dir", "prepare-state: the directory holding the agent's config and state" })
        .add({ "code", "code", "enroll: what an admin made with updraftctl fleet enroll-code or in the console" })
        .add({ "server", "url", "enroll: the fleet server, when the config has none yet" })
        .add({ "root", "file", "enroll: the fleet's root certificate (PEM), when the config has none yet" })
        .add(
            { "request", "file", "enroll: what the window asks for, instead of the three above; starts the agent too" })
        .add({ "changes", "file", "settings-apply: the changes, as the window wrote them" })
        .add({ "sha256", "hash", "settings-apply, enroll --request, keep-updated: of that file" })
        .add({ "look", "", "keep-updated: only say whether it can be turned on, and whether that needs a token" })
        .add({ "sample", "file", "prepare-state: config to start from when there is none" });
    return line;
}

int Daemon::main(int argc, char** argv)
{
    const std::vector<std::string> args = base::Process::arguments(argc, argv);

    if (!args.empty() && args[0] == "proxmox-setup")
    {
        return ProxmoxSetupCommand::run({ args.begin() + 1, args.end() });
    }

    if (!args.empty() && args[0] == "protect-dnsmasq")
    {
        return ProtectDnsmasqCommand::run({ args.begin() + 1, args.end() });
    }

    base::CommandLine line = commandLine();

    std::string why;
    if (!line.parse(argc, argv, &why))
    {
        std::cerr << "error: " << why << " (see --help)\n";
        return 3;
    }

    if (line.answered())
    {
        return 0;
    }

    if (!line.positional().empty())
    {
        return command(line, line.positional().front());
    }

#ifndef UPDRAFTD_SCM
    if (line.isSet("service"))
    {
        std::cerr << "error: --service needs a Windows build with UPDRAFT_WINDOWS_SUPPORT=ON\n";
        return 3;
    }
#endif

#ifndef _WIN32
    if (line.isSet("daemonize") && !daemonize(line.value("pidfile")))
    {
        std::cerr << "error: cannot daemonize\n";
        return 1;
    }
#endif

    return runService(configFile(line), line.isSet("service"));
}

std::string Daemon::configFile(const base::CommandLine& c)
{
    return c.isSet("config") ? c.value("config")
                             : base::AppPaths::configFile(c.isSet("user") ? Scope::User : Scope::System);
}

int Daemon::command(const base::CommandLine& c, const std::string& name)
{
    const Scope scope = c.isSet("user") ? Scope::User : Scope::System;

    if (name == "install-service")
    {
        return installService(configFile(c), scope, false);
    }

    if (name == "uninstall-service")
    {
        return installService(configFile(c), scope, true);
    }

    if (name == "keep-updated")
    {
        return KeepUpdatedCommand::run(c, scope);
    }

    if (name == "restart-service")
    {
        return restartService(scope);
    }

    if (name == "prepare-state")
    {
        return prepareState(c);
    }

    if (name == "enroll")
    {
        return enroll(c, scope);
    }

    if (name == "held-packages")
    {
        return heldPackages(configFile(c));
    }

    if (name == "fingerprint")
    {
        return fingerprint(configFile(c));
    }

    if (name == "settings-apply")
    {
        return OwnFile::run(configFile(c), c.value("changes"), c.value("sha256"));
    }

    if (name == "setting-choices")
    {
        std::cout << SettingChoices::here().dump() << "\n";
        return 0;
    }

    std::cerr << "error: unknown command '" << name << "'\n";
    return 3;
}

bool Daemon::joinFleet(const AgentConfig& cfg, const std::string& code, std::string* why)
{
    io::EventLoop loop;
    io::CurlHttpClient http(loop);

    if (const auto px = AgentService::proxyFor(cfg))
    {
        http.setProxy(*px);
    }
    else
    {
        http.setProxyResolver(&io::SystemProxy::forUrl);
    }

    bool done = false;

    const auto path = [&]
    {
        const auto onJoined = [&](const std::string& w)
        {
            *why = w;

            done = true;
            loop.stop();
        };

        Enrollment::join(cfg, code, std::make_unique<io::ScopedHttpClient>(http), onJoined);
    };

    loop.post(path);
    loop.run();
    return done && why->empty();
}

int Daemon::enroll(const base::CommandLine& c, Scope scope)
{
    const bool asked = c.isSet("request");

    if (!asked && !c.isSet("code"))
    {
        std::cerr << "error: enroll needs --code\n";
        return 3;
    }

    std::string why;

    Enrollment::Request request
    {
        configFile(c),
        c.value("server"),
        c.value("root"),
        c.value("code"),
        scope,
        {}
    };

    if (asked && !Enrollment::read(c.value("request"), c.value("sha256"), &request, &why))
    {
        std::cerr << "error: " << why << "\n";
        return 1;
    }

    const auto cfg = Enrollment::prepare(request, &why);

    if (!cfg)
    {
        std::cerr << "error: " << why << "\n";
        return 1;
    }

    if (!joinFleet(*cfg, request.code, &why))
    {
        std::cerr << "error: " << why << "\n";
        return 1;
    }

    std::cout << "This machine has joined " << cfg->report.url << "\nIts key: " << Enrollment::fingerprint(*cfg, &why)
              << "\n";

    if (asked)
    {
        return OwnFile::tell(request.config) ? 0 : startService(request.config, scope);
    }

    std::cerr << "If the agent runs already, start it again.\n";
    return 0;
}

// For whoever vouches for this machine without having made its code. Run it as the agent's user.
int Daemon::fingerprint(const std::string& configPath)
{
    std::string why;
    const auto log = [](const std::string&, const std::string&) {};
    const auto cfg = CentralSettings::load(configPath, &why, log, false);
    const std::string print = cfg ? Enrollment::fingerprint(*cfg, &why) : std::string();

    if (print.empty())
    {
        std::cerr << "error: " << why << "\n";
        return 1;
    }

    std::cout << print << "\n";
    return 0;
}

// Installers run this (elevated) before the first start; see updraft/agent/StatePrep.h.
int Daemon::prepareState(const base::CommandLine& c)
{
    if (!c.isSet("state-dir"))
    {
        std::cerr << "error: prepare-state needs --state-dir\n";
        return 3;
    }

    std::vector<std::string> done;
    std::string why;
    const bool ok = StatePrep::prepare(c.value("state-dir"), configFile(c), c.value("sample"), &done, &why);

    for (const std::string& d : done)
    {
        std::cerr << "updraftd: " << d << "\n";
    }

    if (!ok)
    {
        std::cerr << "error: " << why << "\n";
        return 1;
    }

    return 0;
}

int Daemon::runService(const std::string& configPath, bool underScm)
{
#ifndef _WIN32
    // Explicit, whoever started us: installed software must be readable by its users (scripts create directories with
    // the process umask), while the agent's own state is protected by its 0700 state directory, not by the umask.
    umask(022);
    std::signal(SIGPIPE, SIG_IGN); // a closed peer is an error return, never the end of the agent
#endif

    // The config names commands this process runs (health checks, the self-update restart) and the root certificate
    // it trusts: refuse one that another user could have written.
    std::string why;
    const bool trusted = base::TrustedPath::isTrusted(configPath, &why);

    if (underScm && trusted)
    {
        base::ServiceLog::keepIn(base::Fs::absolutePath(configPath + "/../updraftd.log"));
    }

    if (!trusted)
    {
        std::cerr << "error: unsafe config file: " << why << "\n";
        return 1;
    }

    io::EventLoop loop;

    watchSignals(loop);
    keepLogSmall(loop);

    const auto serve = [&loop, &configPath]
    {
        return serveOn(loop, configPath);
    };

    return runLoop(loop, serve, underScm);
}

int Daemon::serveOn(io::EventLoop& loop, const std::string& configPath)
{
    Lives lives;
    for (int code = kReload; code == kReload;)
    {
        std::string why;

        const bool hasServed = serve(loop, configPath, &lives, &code, &why);

        if (hasServed && code != kReload)
        {
            return code;
        }

        if (hasServed)
        {
            continue;
        }

        std::cerr << "error: " << why << "\n";

        if (!putBack(configPath, &lives, why))
        {
            return 1;
        }

        code = kReload;
    }

    return 1;
}

// The agent doesn't start with what somebody here changed: a machine without one would get no updates, and nobody could
// change it again from the fleet. So the file from before comes back, and the window says why.
bool Daemon::putBack(const std::string& configPath, Lives* lives, const std::string& why)
{
    if (!lives->ownFile || lives->good.empty() || base::Fs::readFile(configPath, kMaxConfigBytes) == lives->good)
    {
        return false;
    }

    if (const std::string wrong = OwnFile::write(configPath, lives->good); !wrong.empty())
    {
        std::cerr << "error: " << wrong << "\n";
        return false;
    }

    lives->undone = why;
    return true;
}

void Daemon::keepLogSmall(io::EventLoop& loop)
{
    base::ServiceLog::keepSmall();

    const auto callback = [&loop]
    {
        keepLogSmall(loop);
    };

    loop.after(std::chrono::hours(1), callback);
}

// One life of the agent: until the process is told to end, or the fleet changed its settings (kReload).
bool Daemon::serve(io::EventLoop& loop, const std::string& configPath, Lives* lives, int* code, std::string* why)
{
    const CentralSettings::Log log = [](const std::string&, const std::string& m)
    {
        std::cerr << "updraftd: " << m << "\n";
    };

    auto cfg =
        lives->ownFile ? CentralSettings::again(configPath, why, log) : CentralSettings::load(configPath, why, log);

    if (!cfg)
    {
        return false;
    }

    cfg->undone = std::exchange(lives->undone, {});

    io::CurlHttpClient http(loop);

    if (const auto px = AgentService::proxyFor(*cfg))
    {
        http.setProxy(*px);
    }
    else if (!cfg->noProxy)
    {
        http.setProxyResolver(&io::SystemProxy::forUrl);
    }

    AgentService svc(*cfg, { loop, http, &io::Metered::now, Daemon::relayFor(*cfg) });

    if (!svc.start(why))
    {
        return false;
    }

    if (!cfg->undone.empty())
    {
        svc.engine().note("error",
                          "the changed settings were taken back, the agent did not start with them: " + cfg->undone);
    }

    std::cerr << "updraftd: " << (lives->first ? "listening on " : "started again with new settings on ")
              << cfg->ipcName << ", " << cfg->products.size() << " product(s)" << std::endl;

    *code = 0;

    lives->first = lives->ownFile = false;
    lives->good = cfg->own;

    auto onEngineEvent = [&loop, code, lives](const std::string& name, const base::Json& params)
    {
        const bool reload = name == "reloadPending";

        if (reload)
        {
            lives->ownFile = params["own"].asBool();
        }

        if (!reload && name != "restartPending")
        {
            return;
        }

        auto callback = [&loop, code, reload]
        {
            if (*code != kRestartCode)
            {
                *code = reload ? kReload : kRestartCode;
            }

            loop.stop();
        };

        loop.after(std::chrono::seconds(1), std::move(callback));
    };

    svc.engine().addEventListener(std::move(onEngineEvent));
    loop.run();
    return true;
}

// Terminals take the ways to the server that the owner's config names for the live channel, and its proxy.
updraft::agent::RelayConnector Daemon::relayFor(const AgentConfig& c)
{
    using updraft::desk_net::RelayLink;

    return [transports = c.report.liveTransports, proxy = AgentService::proxyFor(c)](
               const std::string& relay, const std::string& session, const std::string& ticket)
    {
        return std::make_unique<RelayLink>(
            RelayLink::Options
            {
                relay,
                session,
                RelayLink::Role::Agent,
                ticket,
                {},
                transports,
                proxy
            });
    };
}

int Daemon::runLoop(io::EventLoop& loop, const std::function<int()>& serve, bool underScm)
{
#ifdef UPDRAFTD_SCM
    if (underScm)
    {
        std::string why;

        const auto rule = [&loop]
        {
            loop.stop();
        };

        if (!ServiceWin::begin(rule, &why))
        {
            std::cerr << "error: " << why << "\n";
            return 1;
        }

        const int code = serve();

        ServiceWin::end(code);
        return code;
    }
#else
    (void)underScm;
#endif
    (void)loop;
    return serve();
}

// SIGINT / SIGTERM end the loop: the handler only writes a byte (async-signal-safe), the loop reads it.
void Daemon::watchSignals(io::EventLoop& loop)
{
#ifndef _WIN32
    if (s_sigPipe[0] < 0 && ::pipe(s_sigPipe) != 0)
    {
        return;
    }

    for (int fd : s_sigPipe)
    {
        ::fcntl(fd, F_SETFD, FD_CLOEXEC);
    }

    const auto callback = [&loop](int)
    {
        loop.stop();
    };

    loop.watch(s_sigPipe[0], io::Reactor::Read, callback);
    std::signal(SIGINT, onSignal);
    std::signal(SIGTERM, onSignal);
#else
    (void)loop;
#endif
}

#ifndef _WIN32
bool Daemon::daemonize(const std::string& pidfile)
{
    if (fork() > 0)
    {
        _exit(0);
    }

    if (setsid() < 0)
    {
        return false;
    }

    if (fork() > 0)
    {
        _exit(0);
    }

    umask(022); // see runService

    if (chdir("/") != 0)
    {
        return false;
    }

    // stdio to /dev/null: the daemon logs to the state database
    (void)!freopen("/dev/null", "r", stdin);
    (void)!freopen("/dev/null", "w", stdout);
    (void)!freopen("/dev/null", "w", stderr);

    if (!pidfile.empty())
    {
        base::Fs::writeFileAtomic(pidfile, std::to_string(base::Process::currentPid()) + "\n",
                                  base::Fs::Access::KeepOrShared);
    }

    return true;
}

#endif
std::string Daemon::serviceText(const ServiceSpec& s)
{
#ifdef __APPLE__
    return ServiceUnit::launchdPlist(s);
#elif defined(__HAIKU__)
    return ServiceUnit::haikuJob(s);
#else
    return ServiceUnit::systemdUnit(s);
#endif
}

// Installed if it wasn't, and running with the config of now.
int Daemon::startService(const std::string& configPath, Scope scope)
{
    if (const int code = installService(configPath, scope, false); code != 0)
    {
        return code;
    }

#ifdef UPDRAFTD_SCM
    return 0; // that started it
#else
    std::vector<std::string> start;
#ifdef __APPLE__
    const std::string domain = scope == Scope::System ? std::string("system") : "gui/" + std::to_string(::getuid());
    start = { "/bin/launchctl", "bootstrap", domain, ServiceUnit::serviceFilePath(scope, base::Platform::homeDir()) };
#elif !defined(__HAIKU__)
    start = { "systemctl" };

    if (scope == Scope::User)
    {
        start.emplace_back("--user");
    }

    start.insert(start.end(), { "enable", "--now", "updraftd.service" });
#endif

    if (!start.empty() && base::Process::run(start.front(), { start.begin() + 1, start.end() }).exitCode == 0)
    {
        return 0;
    }

    const auto again = ServiceUnit::defaultRestartCommand(scope); // it is known to the system already
    if (base::Process::run(again.front(), { again.begin() + 1, again.end() }).exitCode == 0)
    {
        return 0;
    }

    std::cerr << "The settings are in place, but the agent did not start.\n";
    return 1;
#endif
}

// For an installer that put a newer agent in place. One that isn't running yet has nothing to start again.
int Daemon::restartService(Scope scope)
{
    const auto command = ServiceUnit::defaultRestartCommand(scope);
    if (base::Fs::existsAny(ServiceUnit::serviceFilePath(scope, base::Platform::homeDir())))
    {
        base::Process::run(command.front(), { command.begin() + 1, command.end() });
    }

    return 0;
}

#ifndef UPDRAFTD_SCM
int Daemon::writeService(Scope scope, const std::string& path, const std::string& text)
{
    std::string why;
    const std::string dir = base::Fs::utf8(base::Fs::path(path).parent_path());
    if (!base::Fs::makeDirs(dir, &why) || !base::Fs::writeFileAtomic(path, text, base::Fs::Access::KeepOrShared, &why))
    {
        std::cerr << "error: cannot write " << path << " (" << why << ")"
                  << (scope == Scope::System ? ": system services need root\n" : "\n");
        return 1;
    }

    std::cerr << "wrote " << path << "\n";
#ifdef __APPLE__
    std::cerr << "enable with: launchctl bootstrap " << (scope == Scope::System ? "system" : "gui/$(id -u)") << " "
              << path << "\n";
#elif defined(__HAIKU__)
    std::cerr << "it runs from the next restart of this computer\n"; // launch_daemon reads its jobs only then
#else
    std::cerr << "enable with: systemctl " << (scope == Scope::User ? "--user " : "")
              << "enable --now updraftd.service\n";
#endif
    return 0;
}
#endif

// The state database of this configuration, if there is one.
bool Daemon::openState(const std::string& configPath, StateDb* db, std::string* manager)
{
    std::string why;
    const auto log = [](const std::string&, const std::string&) {};
    const auto cfg = CentralSettings::load(configPath, &why, log, false);
    const std::string file = cfg ? cfg->stateDir + "/updraft.db" : std::string();

    *manager = cfg ? cfg->osPackages.manager : std::string();

    return !file.empty() && base::Fs::existsAny(file) && db->open(file);
}

// Without the agent nobody would lift its holds, and those packages would get no updates ever again. Not while the
// agent's own .deb is being removed: dpkg is busy then, and the package's script lifts them as soon as it isn't.
void Daemon::letGoOfPackages(const std::string& configPath)
{
    StateDb db;
    std::string manager;
    if (openState(configPath, &db, &manager))
    {
        os_packages::PackageHolds::liftAll(PackageRunner::readPins(db.setting(PackageRunner::kPins)), manager);
        db.setSetting(PackageRunner::kPins, {});
    }
}

int Daemon::heldPackages(const std::string& configPath)
{
    StateDb db;

    std::string manager;
    if (!openState(configPath, &db, &manager))
    {
        return 0;
    }

    for (const std::string& name : PackageRunner::readPins(db.setting(PackageRunner::kPins)))
    {
        std::cout << name << "\n";
    }

    return 0;
}

int Daemon::installService(const std::string& configPath, Scope scope, bool remove)
{
#ifdef UPDRAFTD_SCM
    // Windows: the Service Control Manager, machine-wide only
    if (scope == Scope::User)
    {
        std::cerr << "error: a Windows service is machine-wide; leave out --user\n";
        return 3;
    }

    std::string err;
    const bool ok =
        remove ? ServiceWin::uninstall(&err)
               : ServiceWin::install(base::Process::executablePath(), base::Fs::absolutePath(configPath), &err);
    if (!ok)
    {
        std::cerr << "error: " << err << "\n";
        return 1;
    }

    std::cerr << (remove ? "removed" : "installed and started") << " the UpdraftAgent service\n";
    return 0;
#else
    const std::string home = base::Platform::homeDir();
    const std::string path = ServiceUnit::serviceFilePath(scope, home);

    if (remove)
    {
        const auto stop = ServiceUnit::stopCommand(scope);
        if (base::Fs::existsAny(path) && !stop.empty())
        {
            base::Process::run(stop.front(), { stop.begin() + 1, stop.end() }); // it may not run
        }

        letGoOfPackages(configPath);

        if (!base::Fs::remove(path))
        {
            std::cerr << "error: cannot remove " << path << "\n";
            return 1;
        }

        std::cerr << "removed " << path << "\n";
        return 0;
    }

    ServiceSpec spec;
    spec.exePath = base::Process::executablePath();

    if (spec.exePath.empty())
    {
        std::cerr << "error: cannot tell where this program is\n";
        return 1;
    }

    spec.configPath = base::Fs::absolutePath(configPath);
    spec.scope = scope;
#ifdef __APPLE__
    spec.logPath = scope == Scope::System ? std::string("/var/log/updraftd.log") : home + "/Library/Logs/updraftd.log";
#endif

    const std::string text = serviceText(spec);

    if (text.empty())
    {
        std::cerr << "error: the service file cannot hold these paths (control characters or invalid UTF-8)\n";
        return 1;
    }

    return writeService(scope, path, text);
#endif
}
