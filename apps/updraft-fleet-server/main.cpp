// updraftfleetd: collects the agents' fleet reports and answers `updraftctl fleet status`. Links no Qt.
//
//   updraftfleetd --port 8444 --data fleet.sqlite --admin-token-file FILE [--tls cert.pem --tls-key key.pem]
//                        [--keep-output-days 30 ... --webhook URL --webhook-secret-file FILE] (HousekeepingOptions.h)
//   updraftfleetd --config server.json [--service]
//   updraftfleetd setup --config server.json --first first.json   (a new fleet's first admin, see SetupCommand.h)
//   updraftfleetd user add|list|enable|disable|reset-password|reset-2fa ...   (accounts, see UserCommand.h)
//
// --config reads the settings from a file (made, with fresh tokens, when there is none); options given on the command
// line win. --service runs under the Windows Service Control Manager, as the installers register it.
//
// The first line on stdout is "listening on <scheme>://<address>:<port>" (tests start it with --port 0 and read it).
// SIGINT or SIGTERM stops it cleanly: open requests end, the database is closed.
#include "EventLog.h"
#include "FleetServer.h"
#include "HousekeepingOptions.h"
#include "ServerConfig.h"
#include "SetupCommand.h"
#include "UserCommand.h"
#include "updraft/base/Fs.h"
#include "updraft/base/ServiceLog.h"
#include "updraft/base/SecretPrompt.h"
#include "updraft/base/Text.h"
#include "updraft/base/ServiceHost.h"
#include "updraft/base/CommandLine.h"
#include "updraft/base/Process.h"
#include "updraft/base/TrustedPath.h"
#include "updraft/io/Termination.h"

#ifdef UPDRAFT_HAVE_POSTGRES
#include "updraft/db_postgres/PostgresDriver.h"
#endif

#include <cstdlib>
#include <iostream>

using updraft::base::CommandLine;

class FleetServerMain
{
public:
    static CommandLine commandLine()
    {
        CommandLine c("updraftfleetd", "Fleet report server for Updraft agents");
        c.sayVersion();
        c.add(
             {
                 "config", "file",
                 "Settings file (JSON: bind, port, data, db_url, admin_token, tls, tls_key, updates, sso); made with fresh tokens when missing.",
                 ""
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
                    "admin-token-file", "file",
                    "File with the shared admin token, - = standard input (accounts are better: updraftfleetd user add).",
                    ""
                })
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
            .add(
            {
                "desk", "", "Also relay screen-sharing sessions and terminals, on the same port (off by default).", ""
            })
            .add({ "desk-port", "port", "The same on a port of its own (0 = any free port).", "" })
            .add({ "desk-url", "url", "The relay's public wss:// address, when a proxy stands in front of it.", "" })
            .add(
            {
                "updates", "folder",
                "Hand out this approved update folder to agents at /updates/, without a token (off by default).", ""
            })
            .add(
                {
                    "updates-upload", "",
                    "Take approved releases and pictures for that folder over the network (needs --root; off by default).",
                    ""
                })
            .add({ "updates-limit", "GiB", "How large the folder may get that way (default 100).", "" })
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
                "automate-keys", "folder",
                "Where this server keeps the key for that: another folder nobody else can read.", ""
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
            .add({ "updates-bind", "address", "Address for these three ports (default: that of --bind).", "" })
            .add(
                {
                    "trusted-proxies", "list",
                    "Reverse proxies whose X-Forwarded-For says who asks: addresses or networks, with commas between them.",
                    ""
                })
            .add({ "tls", "cert", "Serve HTTPS with this PEM certificate (and --tls-key).", "" })
            .add({ "tls-key", "key", "PEM private key for --tls.", "" });
        HousekeepingOptions::add(c);
        return c;
    }

    // The options: the config file's, then the command line's over them; false and *err for a bad file, a bad port
    // or half a TLS pair.
    static bool options(const CommandLine& c, FleetServer::Options* o, std::string* err)
    {
        defaults(c, o);

        if (c.isSet("config") &&
            !(ServerConfig::createIfMissing(c.value("config"), err) && ServerConfig::load(c.value("config"), o, err)))
        {
            return false;
        }

        if (c.isSet("port") && !port(c.value("port"), o, err))
        {
            return false;
        }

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
            }
        };

        for (const auto& [name, field] : overrides)
        {
            if (c.isSet(name))
            {
                *field = c.value(name);
            }
        }

        if (c.isSet("admin-token-file"))
        {
            const auto token = updraft::base::SecretPrompt::fromFile(c.value("admin-token-file"), err);

            if (!token)
            {
                *err = "--admin-token-file: " + *err;
                return false;
            }

            o->adminToken = *token;
        }

        if (c.isSet("trusted-proxies"))
        {
            const auto p =
                updraft::http::TrustedProxies::parse(updraft::base::Text::split(c.value("trusted-proxies"), ','), err);

            if (!p)
            {
                *err = "--trusted-proxies: " + *err;
                return false;
            }

            o->http.proxies = *p;
        }

        if (o->http.tlsCert.empty() != o->http.tlsKey.empty())
        {
            *err = "--tls and --tls-key go together";
            return false;
        }

        if (c.isSet("mcp"))
        {
            o->mcp = true;
        }

        if (c.isSet("mcp-sign-in"))
        {
            o->mcpSignIn = c.value("mcp-sign-in");
        }

        if (c.isSet("desk"))
        {
            o->desk.on = true;
        }

        if (c.isSet("desk-port") && !readPort(c.value("desk-port"), &o->desk.port))
        {
            *err = "invalid --desk-port";
            return false;
        }

        if (c.isSet("desk-url"))
        {
            o->desk.url = c.value("desk-url");
        }

        if (!o->desk.url.empty() && !o->desk.on && o->desk.port < 0)
        {
            *err = "--desk-url needs --desk";
            return false;
        }

        if (c.isSet("old-clients-port") && !readPort(c.value("old-clients-port"), &o->oldClientsPort))
        {
            *err = "invalid --old-clients-port";
            return false;
        }

        if (!o->updates.bind.empty() || c.isSet("updates-bind"))
        {
            const bool any = o->oldClientsPort >= 0 || o->updates.httpPort >= 0 || o->updates.gopherPort >= 0 ||
                             c.isSet("updates-port") || c.isSet("gopher-port");
            if (!any)
            {
                *err = "--updates-bind needs --updates-port, --gopher-port or --old-clients-port";
                return false;
            }
        }

        return updates(c, &o->updates, err) && uploads(c, o, err) && HousekeepingOptions::read(c, o, err);
    }

    // Windows throws away what a service writes, the reason it didn't start included: it goes to a file beside the settings.
    static void keepOutput(const CommandLine& c)
    {
        const std::string config = c.value("config");
        std::string why;
        if (c.isSet("service") && !config.empty() && updraft::base::TrustedPath::isTrusted(config, &why))
        {
            updraft::base::ServiceLog::keepIn(updraft::base::Fs::absolutePath(config + "/../updraftfleetd.log"));
        }
    }

    static bool updates(const CommandLine& c, UpdateFolder::Options* o, std::string* err)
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

    static bool uploads(const CommandLine& c, FleetServer::Options* o, std::string* err)
    {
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

    static void defaults(const CommandLine& c, FleetServer::Options* o)
    {
        port(c.value("port"), o, nullptr);
        o->http.bindAddress = c.value("bind");
        o->http.maxRequest = 4 * 1024 * 1024; // a report batch may carry 20 chunks of script output
    }

    static void sayWhereUpdatesAre(const FleetServer::Options& o, const FleetServer& server)
    {
        const UpdateFolder& u = server.updates();

        if (u.on())
        {
            std::cout << "updates on " << server.scheme() << "://" << o.http.bindAddress << ':' << server.port()
                      << "/updates" << std::endl;
        }

        if (u.httpPort())
        {
            std::cout << "updates on http://" << u.bind() << ':' << u.httpPort() << "/updates" << std::endl;
        }

        if (u.gopherPort())
        {
            std::cout << "updates on gopher://" << u.bind() << ':' << u.gopherPort() << "/1/updates" << std::endl;
        }
    }

    static void sayWhereOldClientsGo(const FleetServer& server)
    {
        if (server.oldClientsPort())
        {
            std::cout << "old clients on http://" << server.updates().bind() << ':' << server.oldClientsPort()
                      << std::endl;
        }
    }

    static void notes(const FleetServer::Options& o, FleetServer& server)
    {
        bool admins = false, shared = false;
        server.exclusively(
            [&]
            {
                for (const auto& a : server.accounts().store().all())
                {
                    admins = admins || a.localAdmin();
                }

                shared = !o.adminToken.empty() && server.accounts().store().isOn("shared_token", true, false);
            });

        if (!admins && !shared)
        {
            std::cerr
                << "note: nobody can use the admin API yet; add an admin: updraftfleetd user add NAME --role admin\n";
        }

        if (shared)
        {
            std::cerr
                << "note: the shared admin token is on, so nobody can tell who did what; give each person an account (updraftfleetd user add), then turn it off (user shared-token off)\n";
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

        const std::string file = FleetServer::sqliteFile(o);
        if (!file.empty() && !updraft::base::TrustedPath::isPrivate(file))
        {
            std::cerr << "note: other users of this machine can read " << file << ", which holds password hashes\n";
        }
    }

    static bool port(const std::string& port, FleetServer::Options* o, std::string* err)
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

private:
    static bool readPort(const std::string& text, int* port)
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
};

int main(int argc, char** argv)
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

    CommandLine c = FleetServerMain::commandLine();
    FleetServer::Options o;
    std::string why;
    const bool parsed = c.parse(argc, argv, &why);

    if (parsed)
    {
        FleetServerMain::keepOutput(c);
    }

    if (!parsed || (!c.helpRequested() && !c.versionRequested() && !FleetServerMain::options(c, &o, &why)))
    {
        std::cerr << "error: " << why << " (see --help)\n";
        return 2;
    }

    if (c.answered())
    {
        return 0;
    }

    o.accounts.events = EventLog::write;
    FleetServer server(o);

    if (!server.start(&why))
    {
        std::cerr << "error: " << why << "\n";
        return 1;
    }

    std::cout << "listening on " << server.scheme() << "://" << o.http.bindAddress << ':' << server.port() << std::endl;

    if (server.desk().on())
    {
        std::cout << "desktop relay on " << server.desk().scheme() << "://" << o.http.bindAddress << ':'
                  << (server.desk().ownPort() ? server.desk().ownPort() : server.port()) << std::endl;
    }

    FleetServerMain::sayWhereUpdatesAre(o, server);
    FleetServerMain::sayWhereOldClientsGo(server);
    FleetServerMain::notes(o, server);
    std::cerr << HousekeepingOptions::note(o.retention);

    if (!c.isSet("service"))
    {
        updraft::io::Termination::wait();
        return 0;
    }

    if (!updraft::base::ServiceHost::begin(
            []
            {
                updraft::io::Termination::request();
            },
            &why))
    {
        std::cerr << "error: " << why << "\n";
        return 1;
    }

    updraft::io::Termination::wait();
    updraft::base::ServiceHost::end(0);
    return 0;
}
