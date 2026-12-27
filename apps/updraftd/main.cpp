// updraftd — the Updraft update agent (headless; standard C++, no Qt).
//   updraftd --config FILE [--foreground | --daemonize [--pidfile F]]
//   updraftd install-service|uninstall-service --config FILE [--user|--system]
//   updraftd enrol --config FILE --code CODE [--server URL --root ROOT.pem]
//   updraftd settings-apply --config FILE --changes FILE --sha256 HASH   (the window runs it)
//   updraftd proxmox-setup --bridge NAME ...
//   updraftd protect-dnsmasq [--from FILE] [--yes]
#include "ProtectDnsmasqCommand.h"
#include "ProxmoxSetupCommand.h"

#include "updraft/agent/AgentService.h"
#include "updraft/agent/CentralSettings.h"
#include "updraft/agent/Enrolment.h"
#include "updraft/agent/OwnFile.h"
#include "updraft/agent/ServiceUnit.h"
#include "updraft/agent/SettingChoices.h"
#include "updraft/agent/StatePrep.h"
#include "updraft/base/CommandLine.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Platform.h"
#include "updraft/base/Process.h"
#include "updraft/base/ServiceLog.h"
#include "updraft/base/TrustedPath.h"
#include "updraft/desk_net/RelayLink.h"
#include "updraft/io/EventLoop.h"
#include "updraft/io/Metered.h"
#include "updraft/io/Scoped.h"
#include "updraft/io/SystemProxy.h"
#include "updraft/io_curl/CurlHttpClient.h"

#include <chrono>
#include <csignal>
#include <functional>
#include <iostream>
#include <utility>
#if defined(UPDRAFT_WINDOWS_SUPPORT) && defined(_WIN32)
#include "ServiceWin.h"
#define UPDRAFTD_SCM 1
#endif
#ifndef _WIN32
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

using namespace updraft;
using namespace updraft::agent;

namespace
{

// The agent's process: its command line, the service files it writes, and the run loop it serves IPC and updates on.
class Daemon
{
public:
    static int main(int argc, char** argv);

private:
    static constexpr int kRestartCode = 75; // self-update: the service manager starts the new binary
    static constexpr int kReload = -1;      // new settings: this process starts the agent again
    static constexpr std::size_t kMaxConfigBytes = 1 << 20;

    static base::CommandLine commandLine();
    static int command(const base::CommandLine& c, const std::string& name);
    static int prepareState(const base::CommandLine& c);
    static std::string configFile(const base::CommandLine& c); // --config, else where the installers put it
    static int enrol(const base::CommandLine& c, Scope scope);
    static int fingerprint(const std::string& configPath);
    static updraft::agent::RelayConnector relayFor(const updraft::agent::AgentConfig& c);
    static int runService(const std::string& configPath, bool underScm);

    // One life of the agent after another, in the same process.
    struct Lives
    {
        bool first = true, ownFile = false;
        std::string good, undone;
    }; // ownFile: started again for a change made here; good: the file it last ran with

    static int serveOn(io::EventLoop& loop, const std::string& configPath);
    static bool serve(io::EventLoop& loop, const std::string& configPath, Lives* lives, int* code, std::string* why);
    static bool putBack(const std::string& configPath, Lives* lives, const std::string& why);
    static int runLoop(io::EventLoop& loop, const std::function<int()>& serve, bool underScm);
    static int installService(const std::string& configPath, Scope scope, bool remove);
    static int startService(const std::string& configPath, Scope scope);
    static std::string serviceText(const ServiceSpec& s);
    static void watchSignals(io::EventLoop& loop);
    static void keepLogSmall(io::EventLoop& loop);
#ifndef _WIN32
    static bool daemonize(const std::string& pidfile);
    static inline int s_sigPipe[2] = { -1, -1 };

    static void onSignal(int)
    {
        const char c = 1;
        (void)!::write(s_sigPipe[1], &c, 1);
    }
#endif
};

base::CommandLine Daemon::commandLine()
{
    base::CommandLine c("updraftd", "Updraft update agent");
    c.sayVersion();
    c.positionals(
        0, 1,
        "[install-service | uninstall-service | enrol | fingerprint | prepare-state | settings-apply | setting-choices | proxmox-setup | protect-dnsmasq]");
    c.add({ "config", "file", "Agent configuration (JSON); default: " + base::AppPaths::configFile(Scope::System) })
        .add({ "foreground", "", "Run in the foreground (default; for launchd/systemd/dev)" })
        .add({ "daemonize", "", "Detach from the terminal (POSIX; for systems without a service manager)" })
        .add({ "pidfile", "file", "Write the daemon's pid here (with --daemonize)" })
        .add({ "user", "", "Per-user scope" })
        .add({ "system", "", "Machine-wide scope (default)" })
        .add({ "service", "", "Run under the Windows Service Control Manager" })
        .add({ "state-dir", "dir", "prepare-state: the directory holding the agent's config and state" })
        .add({ "code", "code", "enrol: what an admin made with updraftctl fleet enrol-code or in the console" })
        .add({ "server", "url", "enrol: the fleet server, when the config has none yet" })
        .add({ "root", "file", "enrol: the fleet's root certificate (PEM), when the config has none yet" })
        .add({ "request", "file", "enrol: what the window asks for, instead of the three above; starts the agent too" })
        .add({ "changes", "file", "settings-apply: the changes, as the window wrote them" })
        .add({ "sha256", "hash", "settings-apply, enrol --request: of that file" })
        .add({ "sample", "file", "prepare-state: config to start from when there is none" });
    return c;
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

    base::CommandLine c = commandLine();

    std::string why;
    if (!c.parse(argc, argv, &why))
    {
        std::cerr << "error: " << why << " (see --help)\n";
        return 3;
    }

    if (c.answered())
    {
        return 0;
    }

    if (!c.positional().empty())
    {
        return command(c, c.positional().front());
    }

#ifndef UPDRAFTD_SCM
    if (c.isSet("service"))
    {
        std::cerr << "error: --service needs a Windows build with UPDRAFT_WINDOWS_SUPPORT=ON\n";
        return 3;
    }
#endif

#ifndef _WIN32
    if (c.isSet("daemonize") && !daemonize(c.value("pidfile")))
    {
        std::cerr << "error: cannot daemonize\n";
        return 1;
    }
#endif

    return runService(configFile(c), c.isSet("service"));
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

    if (name == "prepare-state")
    {
        return prepareState(c);
    }

    if (name == "enrol")
    {
        return enrol(c, scope);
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

int Daemon::enrol(const base::CommandLine& c, Scope scope)
{
    const bool asked = c.isSet("request");

    if (!asked && !c.isSet("code"))
    {
        std::cerr << "error: enrol needs --code\n";
        return 3;
    }

    std::string why;

    Enrolment::Request r
    {
        configFile(c),
        c.value("server"),
        c.value("root"),
        c.value("code"),
        scope,
        {}
    };

    if (asked && !Enrolment::read(c.value("request"), c.value("sha256"), &r, &why))
    {
        std::cerr << "error: " << why << "\n";
        return 1;
    }

    const auto cfg = Enrolment::prepare(r, &why);

    if (!cfg)
    {
        std::cerr << "error: " << why << "\n";
        return 1;
    }

    io::EventLoop loop;
    io::CurlHttpClient http(loop);

    if (const auto px = AgentService::proxyFor(*cfg))
    {
        http.setProxy(*px);
    }
    else
    {
        http.setProxyResolver(&io::SystemProxy::forUrl);
    }

    bool done = false;
    loop.post(
        [&]
        {
            Enrolment::join(*cfg, r.code, std::make_unique<io::ScopedHttpClient>(http),
                            [&](const std::string& w)
                            {
                                why = w;
                                done = true;
                                loop.stop();
                            });
        });
    loop.run();

    if (!done || !why.empty())
    {
        std::cerr << "error: " << why << "\n";
        return 1;
    }

    std::cout << "This machine has joined " << cfg->report.url << "\nIts key: " << Enrolment::fingerprint(*cfg, &why)
              << "\n";

    if (asked)
    {
        return OwnFile::tell(r.config) ? 0 : startService(r.config, scope);
    }

    std::cerr << "If the agent runs already, start it again.\n";
    return 0;
}

// For whoever vouches for this machine without having made its code. Run it as the agent's user.
int Daemon::fingerprint(const std::string& configPath)
{
    std::string why;
    const auto cfg = CentralSettings::load(configPath, &why, [](const std::string&, const std::string&) {}, false);
    const std::string print = cfg ? Enrolment::fingerprint(*cfg, &why) : std::string();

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
    return runLoop(
        loop,
        [&loop, &configPath]
        {
            return serveOn(loop, configPath);
        },
        underScm);
}

int Daemon::serveOn(io::EventLoop& loop, const std::string& configPath)
{
    Lives lives;
    for (int code = kReload; code == kReload;)
    {
        std::string why;

        if (serve(loop, configPath, &lives, &code, &why))
        {
            if (code != kReload)
            {
                return code;
            }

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

// The agent doesn't start with what somebody here changed: a machine without one would get no updates, and nobody could change it again from
// the fleet. So the file from before comes back, and the window says why.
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
    loop.after(std::chrono::hours(1),
               [&loop]
               {
                   keepLogSmall(loop);
               });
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
    svc.engine().addEventListener(
        [&loop, code, lives](const std::string& name, const base::Json& params)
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

            loop.after(std::chrono::seconds(1),
                       [&loop, code, reload]
                       {
                           if (*code != kRestartCode)
                           {
                               *code = reload ? kReload : kRestartCode;
                           }

                           loop.stop();
                       });
        });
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
        if (!ServiceWin::begin(
                [&loop]
                {
                    loop.stop();
                },
                &why))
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

    loop.watch(s_sigPipe[0], io::Reactor::Read,
               [&loop](int)
               {
                   loop.stop();
               });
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

    std::cerr << "The computer has joined, but its agent did not start.\n";
    return 1;
#endif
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
        if (!base::Fs::remove(path))
        {
            std::cerr << "error: cannot remove " << path << "\n";
            return 1;
        }

        std::cerr << "removed " << path << "\n";
        return 0;
    }

    ServiceSpec s;
    s.exePath = base::Process::executablePath();

    if (s.exePath.empty())
    {
        std::cerr << "error: cannot tell where this program is\n";
        return 1;
    }

    s.configPath = base::Fs::absolutePath(configPath);
    s.scope = scope;
#ifdef __APPLE__
    s.logPath = scope == Scope::System ? std::string("/var/log/updraftd.log") : home + "/Library/Logs/updraftd.log";
#endif
    const std::string text = serviceText(s);

    if (text.empty())
    {
        std::cerr << "error: the service file cannot hold these paths (control characters or invalid UTF-8)\n";
        return 1;
    }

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
#endif
}

} // namespace

int main(int argc, char** argv)
{
    return Daemon::main(argc, argv);
}
