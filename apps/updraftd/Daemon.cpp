#include "Daemon.h"

#include "GitHubSetupCommand.h"
#include "HeldPackages.h"
#include "KeepUpdatedCommand.h"
#include "ProcessHost.h"
#include "ProtectDnsmasqCommand.h"
#include "ProxmoxSetupCommand.h"
#include "ServiceSetup.h"
#include "updraft/agent/AgentService.h"
#include "updraft/agent/CentralSettings.h"
#include "updraft/agent/Enrollment.h"
#include "updraft/agent/OwnFile.h"
#include "updraft/agent/SettingChoices.h"
#include "updraft/agent/StatePrep.h"
#include "updraft/agent_config/AgentConfig.h"
#include "updraft/base/CommandLine.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Process.h"
#include "updraft/base/ServiceLog.h"
#include "updraft/base/TrustedPath.h"
#include "updraft/desk_net/RelayLink.h"
#include "updraft/io/EventLoop.h"
#include "updraft/io/Metered.h"
#include "updraft/io/ScopedHttpClient.h"
#include "updraft/io/SystemProxy.h"
#include "updraft/io_curl/CurlHttpClient.h"

#include <chrono>
#include <functional>
#include <iostream>
#include <utility>

using namespace updraft;
using namespace updraft::agent;

base::CommandLine Daemon::commandLine()
{
    base::CommandLine line("updraftd", "Updraft update agent");

    line.sayVersion();
    line.positionals(
        0, 1,
        "[install-service | uninstall-service | restart-service | keep-updated | enroll | fingerprint | held-packages | prepare-state | settings-apply | setting-choices | proxmox-setup | github-setup | protect-dnsmasq]");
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

    if (!args.empty() && args[0] == "github-setup")
    {
        return GitHubSetupCommand::run({ args.begin() + 1, args.end() });
    }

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

    if (line.isSet("service") && !ProcessHost::here().takesService())
    {
        std::cerr << "error: --service is for Windows\n";
        return 3;
    }

    if (line.isSet("daemonize") && !ProcessHost::here().leaveTerminal(line.value("pidfile")))
    {
        std::cerr << "error: cannot daemonize\n";
        return 1;
    }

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
        return ServiceSetup::here().install(configFile(c), scope);
    }

    if (name == "uninstall-service")
    {
        return ServiceSetup::here().remove(configFile(c), scope);
    }

    if (name == "keep-updated")
    {
        return KeepUpdatedCommand::run(c, scope);
    }

    if (name == "restart-service")
    {
        return ServiceSetup::here().restart(scope);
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
        return HeldPackages::print(configFile(c));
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
    bool joined = false;

    const auto work = [&](io::EventLoop&, io::HttpClient& http, const std::function<void()>& done)
    {
        const auto onJoined = [&, done](const std::string& w)
        {
            *why = w;

            joined = w.empty();
            done();
        };

        Enrollment::join(cfg, code, std::make_unique<io::ScopedHttpClient>(http), onJoined);
    };

    online(AgentService::proxyFor(cfg), work);
    return joined;
}

void Daemon::online(const std::optional<io::Proxy>& proxy, const Online& work)
{
    io::EventLoop loop;
    io::CurlHttpClient http(loop);

    if (proxy)
    {
        http.setProxy(*proxy);
    }
    else
    {
        http.setProxyResolver(&io::SystemProxy::forUrl);
    }

    const auto path = [&]
    {
        const auto done = [&loop]
        {
            loop.stop();
        };

        work(loop, http, done);
    };

    loop.post(path);
    loop.run();
}

// Everything from the code: who made it answers on the local network.
std::optional<FleetByCode::Found> Daemon::findFleet(const Enrollment::Request& request, std::string* why)
{
    std::optional<FleetByCode::Found> result;
    std::unique_ptr<FleetByCode> finder;

    const auto work = [&](io::EventLoop& loop, io::HttpClient& http, const std::function<void()>& done)
    {
        finder = std::make_unique<FleetByCode>(loop, std::make_unique<io::ScopedHttpClient>(http),
                                               &discover::Seeker::askAll);

        const auto onFound = [&, done](const std::optional<FleetByCode::Found>& found, const std::string& w)
        {
            result = found;

            *why = w;

            done();
        };

        finder->find(request.code, Enrollment::machineIdOf(request), onFound);
    };

    std::cerr << "Looking for the fleet server...\n";
    online({}, work);
    return result;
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

    const bool search = Enrollment::onlyCode(request);
    const auto found = search ? findFleet(request, &why) : std::nullopt;

    if (search && !found)
    {
        std::cerr << "error: " << why << (asked ? "" : " (--server, --root)") << "\n";
        return 1;
    }

    if (found)
    {
        Enrollment::take(*found, &request);
    }

    const auto cfg = Enrollment::prepare(request, &why);

    if (cfg && found)
    {
        why = Enrollment::keep(*found, *cfg);
    }

    if (!cfg || !why.empty())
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
        return OwnFile::tell(request.config) ? 0 : ServiceSetup::here().start(request.config, scope);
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
    ProcessHost::here().prepare();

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

    ProcessHost::here().watch(loop);
    keepLogSmall(loop);

    const auto serve = [&loop, &configPath]
    {
        return serveOn(loop, configPath);
    };

    return ProcessHost::here().run(loop, serve, underScm);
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
