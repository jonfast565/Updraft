#include "FleetServerMain.h"

#include "EventLog.h"
#include "FleetServer.h"
#include "HousekeepingOptions.h"
#include "ServerConfig.h"
#include "SetupCommand.h"
#include "updraft/base/CommandLine.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Process.h"
#include "updraft/base/ServiceHost.h"
#include "updraft/base/ServiceLog.h"
#include "updraft/base/Text.h"
#include "updraft/base/TrustedPath.h"
#include "updraft/certs/HostName.h"
#include "updraft/fleet/LocalServers.h"
#include "updraft/io/Termination.h"
#include "UserCommand.h"
#ifdef UPDRAFT_HAVE_POSTGRES
#include "updraft/db_postgres/PostgresDriver.h"
#endif

#include <cstdlib>
#include <iostream>

updraft::base::CommandLine FleetServerMain::commandLine()
{
    updraft::base::CommandLine line("updraftfleetd", "Fleet report server for Updraft agents");

    line.sayVersion();
    line.add(
    {
        "config", "file",
        "Settings file (JSON: bind, port, data, db_url, tls, tls_key, updates, sso); made when missing.", ""
    })
        .add({ "service", "", "Run under the Windows Service Control Manager." })
        .add(
        {
            "db-url", "url",
            "Database url: sqlite:///path/file.db or postgres://user:pw@host/db (overrides --data).", ""
        })
        .add({ "bind", "address", "Address to listen on (default 127.0.0.1).", "127.0.0.1" })
        .add({ "port", "port", "Port (0 = any free port).", "8444" })
        .add({ "data", "file", "SQLite file for the reports (default: in memory).", "" })
        .add(
            {
                "mcp", "",
                "Let AI clients use the admin API at /mcp, with access keys that people make in the console (off by default).",
                ""
            })
        .add(
            {
                "mcp-sign-in", "url",
                "Let AI clients also sign people in on a page of this server (OAuth). This is its public address, such as https://fleet.example.com:8444 (needs --mcp).",
                ""
            })
        .add({ "desk", "", "Also relay screen-sharing sessions and terminals, on the same port (off by default).", "" })
        .add({ "desk-port", "port", "The same on a port of its own (0 = any free port).", "" })
        .add({ "desk-url", "url", "The relay's public wss:// address, when a proxy stands in front of it.", "" })
        .add(
        {
            "files-dir", "folder",
            "Keep encrypted files here on their way to and from machines, up to 7 days (off by default).", ""
        })
        .add({ "files-limit", "GiB", "How much of them it keeps (default 20).", "" })
        .add(
        {
            "updates", "folder",
            "Hand out this approved update folder to agents at /updates/, without a token (off by default).", ""
        })
        .add(
        {
            "updates-upload", "",
            "Take approved releases and pictures for that folder over the network (needs --root; off by default).", ""
        })
        .add({ "updates-limit", "GiB", "How large the folder may get that way (default 100).", "" })
        .add(
            {
                "github-api", "url",
                "GitHub's API for packages whose releases are there, for a company's own GitHub (default https://api.github.com).",
                ""
            })
        .add(
            {
                "root", "file",
                "The fleet's root certificate (PEM), so this server checks signatures too; needed for commands two people sign.",
                ""
            })
        .add(
            {
                "approve-as", "account",
                "Approve everyday work for admins, as this account of the trust file (with --approval-keys, --updates and --root).",
                ""
            })
        .add(
        {
            "approval-keys", "folder",
            "Where this server keeps the key it makes for that: a folder nobody else can read.", ""
        })
        .add(
            {
                "automate-as", "account",
                "Approve commands without a person, for access keys made for that: an automation account of the trust file (with --automate-keys; docs/mcp.md).",
                ""
            })
        .add(
        {
            "automate-keys", "folder", "Where this server keeps the key for that: another folder nobody else can read.",
            ""
        })
        .add(
        {
            "updates-port", "port",
            "The same over plain HTTP on a port of its own, for old systems (0 = any free port).", ""
        })
        .add({ "gopher-port", "port", "The same over gopher, usually 70 (0 = any free port).", "" })
        .add(
            {
                "old-clients-port", "port",
                "Lets Windows 3.1 to 8.1, System 6 to Mac OS 9 and old Mac OS X join and report, sealed, and get updates: plain HTTP on a port of its own (with --approve-as).",
                ""
            })
        .add(
            {
                "no-find", "",
                "Don't answer machines and consoles nearby that look for their fleet's server (UDP; it answers once it has --approve-as).",
                ""
            })
        .add({ "find-port", "port", "The UDP port for that (default 8445, where they ask).", "" })
        .add({ "find-url", "url", "What to answer when a proxy stands in front: its https address.", "" })
        .add({ "updates-bind", "address", "Address for these three ports (default: that of --bind).", "" })
        .add(
        {
            "trusted-proxies", "list",
            "Reverse proxies whose X-Forwarded-For says who asks: addresses or networks, with commas between them.", ""
        })
        .add({ "tls", "cert", "Serve HTTPS with this PEM certificate (and --tls-key).", "" })
        .add({ "tls-key", "key", "PEM private key for --tls.", "" });
    HousekeepingOptions::add(line);
    return line;
}

bool FleetServerMain::options(const updraft::base::CommandLine& c, FleetServer::Options* o, std::string* err)
{
    defaults(c, o);
    o->find.on = true; // unless the file says no

    if (c.isSet("config") &&
        !(ServerConfig::createIfMissing(c.value("config"), err) && ServerConfig::load(c.value("config"), o, err)))
    {
        return false;
    }

    takeTexts(c, o);
    takeSwitches(c, o);
    return readPorts(c, o, err) && readProxies(c, o, err) && fitTogether(c, *o, err) && updates(c, &o->updates, err) &&
           uploads(c, o, err) && HousekeepingOptions::read(c, o, err);
}

void FleetServerMain::takeTexts(const updraft::base::CommandLine& c, FleetServer::Options* o)
{
    const std::pair<const char*, std::string*> overrides[] =
    {
        {
            "bind",
            &o->http.bindAddress
        },
        {
            "tls",
            &o->http.tlsCert
        },
        {
            "tls-key",
            &o->http.tlsKey
        },
        {
            "data",
            &o->dataFile
        },
        {
            "db-url",
            &o->dbUrl
        },
        {
            "root",
            &o->rootFile
        },
        {
            "github-api",
            &o->follower.api
        },
        {
            "approve-as",
            &o->approver.account
        },
        {
            "approval-keys",
            &o->approver.keys
        },
        {
            "automate-as",
            &o->automation.account
        },
        {
            "automate-keys",
            &o->automation.keys
        },
        {
            "mcp-sign-in",
            &o->mcpSignIn
        },
        {
            "desk-url",
            &o->desk.url
        },
        {
            "find-url",
            &o->find.url
        }
    };

    for (const auto& [name, field] : overrides)
    {
        if (c.isSet(name))
        {
            *field = c.value(name);
        }
    }
}

void FleetServerMain::takeSwitches(const updraft::base::CommandLine& c, FleetServer::Options* o)
{
    if (c.isSet("mcp"))
    {
        o->mcp = true;
    }

    if (c.isSet("no-find"))
    {
        o->find.on = false;
    }

    if (c.isSet("desk"))
    {
        o->desk.on = true;
    }
}

bool FleetServerMain::readProxies(const updraft::base::CommandLine& c, FleetServer::Options* o, std::string* err)
{
    if (!c.isSet("trusted-proxies"))
    {
        return true;
    }

    const auto proxies =
        updraft::http::TrustedProxies::parse(updraft::base::Text::split(c.value("trusted-proxies"), ','), err);

    if (!proxies)
    {
        *err = "--trusted-proxies: " + *err;

        return false;
    }

    o->http.proxies = *proxies;
    return true;
}

bool FleetServerMain::readPorts(const updraft::base::CommandLine& c, FleetServer::Options* o, std::string* err)
{
    if (c.isSet("port") && !port(c.value("port"), o, err))
    {
        return false;
    }

    if (c.isSet("desk-port") && !readPort(c.value("desk-port"), &o->desk.port))
    {
        *err = "invalid --desk-port";

        return false;
    }

    if (c.isSet("find-port") && !readPort(c.value("find-port"), &o->find.port))
    {
        *err = "invalid --find-port";

        return false;
    }

    if (c.isSet("old-clients-port") && !readPort(c.value("old-clients-port"), &o->oldClientsPort))
    {
        *err = "invalid --old-clients-port";

        return false;
    }

    return true;
}

// Options that make no sense without another one
bool FleetServerMain::fitTogether(const updraft::base::CommandLine& c, const FleetServer::Options& o, std::string* err)
{
    if (o.http.tlsCert.empty() != o.http.tlsKey.empty())
    {
        *err = "--tls and --tls-key go together";

        return false;
    }

    if (!o.desk.url.empty() && !o.desk.on && o.desk.port < 0)
    {
        *err = "--desk-url needs --desk";

        return false;
    }

    const bool wantsUpdates = !o.updates.bind.empty() || c.isSet("updates-bind");
    const bool servesUpdates = o.oldClientsPort >= 0 || o.updates.httpPort >= 0 || o.updates.gopherPort >= 0 ||
                               c.isSet("updates-port") || c.isSet("gopher-port");
    if (wantsUpdates && !servesUpdates)
    {
        *err = "--updates-bind needs --updates-port, --gopher-port or --old-clients-port";

        return false;
    }

    return true;
}

void FleetServerMain::keepOutput(const updraft::base::CommandLine& c)
{
    const std::string config = c.value("config");
    std::string why;
    if (c.isSet("service") && !config.empty() && updraft::base::TrustedPath::isTrusted(config, &why))
    {
        updraft::base::ServiceLog::keepIn(updraft::base::Fs::absolutePath(config + "/../updraftfleetd.log"));
    }
}

bool FleetServerMain::updates(const updraft::base::CommandLine& c, UpdateFolder::Options* o, std::string* err)
{
    if (c.isSet("updates"))
    {
        o->folder = c.value("updates");
    }

    if (c.isSet("updates-bind"))
    {
        o->bind = c.value("updates-bind");
    }

    for (const auto& [name, field] :
         { std::pair{ "updates-port", &o->httpPort }, std::pair{ "gopher-port", &o->gopherPort } })
    {
        if (c.isSet(name) && !readPort(c.value(name), field))
        {
            *err = std::string("invalid --") + name;

            return false;
        }
    }

    *err = UpdateFolder::Options::problem(*o);

    return err->empty();
}

bool FleetServerMain::uploads(const updraft::base::CommandLine& c, FleetServer::Options* o, std::string* err)
{
    if (c.isSet("files-dir"))
    {
        o->files.folder = updraft::base::Fs::absolutePath(c.value("files-dir"));
    }

    if (c.isSet("files-limit") && !FileShelf::Options::limitFrom(c.value("files-limit"), &o->files))
    {
        *err = "invalid --files-limit";

        return false;
    }

    if (c.isSet("updates-upload"))
    {
        o->repository.on = true;
    }

    if (c.isSet("updates-limit") && !Repository::Options::limitFrom(c.value("updates-limit"), &o->repository))
    {
        *err = "invalid --updates-limit";

        return false;
    }

    *err = Repository::Options::problem(o->repository, o->updates.folder, o->rootFile);

    return err->empty();
}

void FleetServerMain::sayWhereUpdatesAre(const FleetServer::Options& o, const FleetServer& server)
{
    const UpdateFolder& folder = server.updates();

    if (folder.on())
    {
        std::cout << "updates on " << server.scheme() << "://" << o.http.bindAddress << ':' << server.port()
                  << "/updates" << std::endl;
    }

    if (folder.httpPort())
    {
        std::cout << "updates on http://" << folder.bind() << ':' << folder.httpPort() << "/updates" << std::endl;
    }

    if (folder.gopherPort())
    {
        std::cout << "updates on gopher://" << folder.bind() << ':' << folder.gopherPort() << "/1/updates" << std::endl;
    }
}

void FleetServerMain::notes(const FleetServer::Options& o, FleetServer& server)
{
    bool admins = false;

    const auto lookAtAccounts = [&]
    {
        for (const auto& a : server.accounts().store().all())
        {
            admins = admins || a.localAdmin();
        }
    };

    server.exclusively(lookAtAccounts);

    if (!admins)
    {
        std::cerr
            << (FleetServer::databaseUrl(o) == "sqlite::memory:"
                    ? "note: there is no admin, and this server forgets accounts when it stops; give it a database (--data FILE)\n"
                    : "note: there is no admin with a password yet; add one: updraftfleetd user add NAME --role admin, with this server's --config, --data or --db-url\n");
    }

    if (o.accounts.sso)
    {
        std::cerr << "note: company sign-in works at " << o.accounts.sso->publicUrl
                  << "; register this redirect address with the provider: http://127.0.0.1"
                  << o.accounts.sso->redirectPath() << "\n";
    }

    if (o.accounts.sso && !o.mcpSignIn.empty())
    {
        std::cerr << "note: for company sign-in to /mcp register this redirect address too: "
                  << o.accounts.sso->pageRedirect() << "\n";
    }

    if (o.approver.on() && !server.findProblem().empty())
    {
        std::cerr << "note: machines and consoles nearby can't find this server by themselves: " << server.findProblem()
                  << "\n";
    }

    const std::string file = FleetServer::sqliteFile(o);
    if (!file.empty() && !updraft::base::TrustedPath::isPrivate(file))
    {
        std::cerr << "note: other users of this machine can read " << file << ", which holds password hashes\n";
    }
}

bool FleetServerMain::port(const std::string& port, FleetServer::Options* o, std::string* err)
{
    char* end = nullptr;
    const unsigned long n = std::strtoul(port.c_str(), &end, 10);

    if (port.empty() || *end != '\0' || n > 65535)
    {
        if (err)
        {
            *err = "invalid --port";
        }

        return false;
    }

    o->http.port = std::uint16_t(n);
    return true;
}

bool FleetServerMain::readPort(const std::string& text, int* port)
{
    char* end = nullptr;
    const unsigned long n = std::strtoul(text.c_str(), &end, 10);

    if (text.empty() || *end != '\0' || n > 65535)
    {
        return false;
    }

    *port = int(n);

    return true;
}

int FleetServerMain::main(int argc, char** argv)
{
    updraft::io::Termination::block(); // before the server thread starts
#ifdef UPDRAFT_HAVE_POSTGRES
    updraft::db::PostgresDriver::install();
#endif

    const auto args = updraft::base::Process::arguments(argc, argv);

    if (!args.empty() && args[0] == "setup")
    {
        return SetupCommand::run({ args.begin() + 1, args.end() });
    }

    if (!args.empty() && args[0] == "user")
    {
        return UserCommand::run({ args.begin() + 1, args.end() });
    }

    FleetServer::Options options;
    bool asService = false;
    const std::optional<int> code = read(argc, argv, &options, &asService);

    return code ? *code : serve(options, asService);
}

// An exit code when the command line was wrong, or asked for nothing but an answer
std::optional<int> FleetServerMain::read(int argc, char** argv, FleetServer::Options* options, bool* asService)
{
    updraft::base::CommandLine line = commandLine();
    std::string why;
    const bool parsed = line.parse(argc, argv, &why);

    if (parsed)
    {
        keepOutput(line);
    }

    const bool wantsAnswer = line.helpRequested() || line.versionRequested();
    if (!parsed || (!wantsAnswer && !FleetServerMain::options(line, options, &why)))
    {
        std::cerr << "error: " << why << " (see --help)\n";
        return 2;
    }

    if (line.answered())
    {
        return 0;
    }

    options->accounts.events = EventLog::write;

    *asService = line.isSet("service");

    return std::nullopt;
}

int FleetServerMain::serve(const FleetServer::Options& options, bool asService)
{
    FleetServer server(options);

    std::string why;
    if (!server.start(&why))
    {
        std::cerr << "error: " << why << "\n";
        return 1;
    }

    sayWhereItListens(options, server);
    notes(options, server);
    std::cerr << HousekeepingOptions::note(options.retention);

    noteAddress(options, server);

    if (!asService)
    {
        updraft::io::Termination::wait();
    }

    const int code = asService ? runAsService() : 0;

    updraft::fleet::LocalServers::system().forget();
    return code;
}

// For the console on this computer. A port that is another one each time is no address to keep.
void FleetServerMain::noteAddress(const FleetServer::Options& options, const FleetServer& server)
{
    using updraft::fleet::LocalServers;

    if (options.http.port == 0)
    {
        return;
    }

    constexpr std::size_t kMaxCertificate = 1024 * 1024;
    const bool isTls = !options.http.tlsCert.empty();
    const auto pem = isTls ? updraft::base::Fs::readFile(options.http.tlsCert, kMaxCertificate) : std::nullopt;
    const std::string name = pem ? updraft::certs::HostName::of(*pem) : std::string();
    const std::string url =
        isTls && name.empty() ? std::string() : LocalServers::address(options.http.bindAddress, server.port(), name);

    if (url.empty())
    {
        return;
    }

    if (const std::string why = LocalServers::system().note(url); !why.empty())
    {
        std::cerr << "note: a console on this computer won't find this server by itself: " << why << "\n";
    }
}

void FleetServerMain::sayWhereItListens(const FleetServer::Options& options, FleetServer& server)
{
    std::cout << "listening on " << server.scheme() << "://" << options.http.bindAddress << ':' << server.port()
              << std::endl;

    if (server.desk().on())
    {
        std::cout << "desktop relay on " << server.desk().scheme() << "://" << options.http.bindAddress << ':'
                  << (server.desk().ownPort() ? server.desk().ownPort() : server.port()) << std::endl;
    }

    if (server.findPort())
    {
        std::cout << "found by asking on UDP port " << server.findPort() << std::endl;
    }

    sayWhereUpdatesAre(options, server);
    sayWhereOldClientsGo(server);
}

int FleetServerMain::runAsService()
{
    const auto stop = []
    {
        updraft::io::Termination::request();
    };

    std::string why;
    if (!updraft::base::ServiceHost::begin(stop, &why))
    {
        std::cerr << "error: " << why << "\n";
        return 1;
    }

    updraft::io::Termination::wait();
    updraft::base::ServiceHost::end(0);
    return 0;
}
