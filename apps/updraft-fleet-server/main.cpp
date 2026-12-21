// updraft-fleet-server: collects the agents' fleet reports and answers `updraftctl fleet status`. Links no Qt.
//
//   updraft-fleet-server --port 8444 --data fleet.sqlite --report-token AGENTS --admin-token ADMIN [--tls cert.pem --tls-key key.pem]
//                        [--keep-output-days 30 ... --webhook URL --webhook-secret-file FILE] (HousekeepingOptions.h)
//   updraft-fleet-server --config server.json [--service]
//
// --config reads the settings from a file (made, with fresh tokens, when there is none); options given on the command
// line win. --service runs under the Windows Service Control Manager, as the installers register it.
//
// The first line on stdout is "listening on <scheme>://<address>:<port>" (tests start it with --port 0 and read it).
// SIGINT or SIGTERM stops it cleanly: open requests end, the database is closed.
#include "FleetServer.h"
#include "HousekeepingOptions.h"
#include "ServerConfig.h"
#include "updraft/base/ServiceHost.h"
#include "updraft/base/CommandLine.h"
#include "updraft/io/Termination.h"

#ifdef UPDRAFT_HAVE_POSTGRES
#include "updraft/db_postgres/PostgresDriver.h"
#endif

#include <cstdlib>
#include <iostream>

using updraft::base::CommandLine;

class FleetServerMain {
public:
    static CommandLine commandLine()
    {
        CommandLine c("updraft-fleet-server", "Fleet report server for Updraft agents");
        c.add({"config", "file", "Settings file (JSON: bind, port, data, db_url, report_token, admin_token, tls, tls_key); made with fresh tokens when missing.", ""})
            .add({"service", "", "Run under the Windows Service Control Manager."})
            .add({"db-url", "url", "Database url: sqlite:///path/file.db or postgres://user:pw@host/db (overrides --data).", ""})
            .add({"bind", "address", "Address to listen on (default 127.0.0.1).", "127.0.0.1"})
            .add({"port", "port", "Port (0 = any free port).", "8444"})
            .add({"data", "file", "SQLite file for the reports (default: in memory).", ""})
            .add({"report-token", "token", "Agents must send this bearer token (agent config report.token).", ""})
            .add({"admin-token", "token", "Enables /admin/fleet for requests with this bearer token.", ""})
            .add({"tls", "cert", "Serve HTTPS with this PEM certificate (and --tls-key).", ""})
            .add({"tls-key", "key", "PEM private key for --tls.", ""});
        HousekeepingOptions::add(c);
        return c;
    }

    // The options: the config file's, then the command line's over them; false and *err for a bad file, a bad port
    // or half a TLS pair.
    static bool options(const CommandLine &c, FleetServer::Options *o, std::string *err)
    {
        defaults(c, o);
        if (c.isSet("config") && !(ServerConfig::createIfMissing(c.value("config"), err) && ServerConfig::load(c.value("config"), o, err)))
            return false;
        if (c.isSet("port") && !port(c.value("port"), o, err)) return false;
        const std::pair<const char *, std::string *> overrides[] = {
            {"bind", &o->http.bindAddress}, {"tls", &o->http.tlsCert}, {"tls-key", &o->http.tlsKey}, {"data", &o->dataFile},
            {"db-url", &o->dbUrl}, {"report-token", &o->reportToken}, {"admin-token", &o->adminToken}};
        for (const auto &[name, field] : overrides)
            if (c.isSet(name)) *field = c.value(name);
        if (o->http.tlsCert.empty() != o->http.tlsKey.empty()) { *err = "--tls and --tls-key go together"; return false; }
        return HousekeepingOptions::read(c, o, err);
    }

    static void defaults(const CommandLine &c, FleetServer::Options *o)
    {
        port(c.value("port"), o, nullptr);
        o->http.bindAddress = c.value("bind");
        o->http.maxRequest = 4 * 1024 * 1024;   // a report batch may carry 20 chunks of script output
    }

    static bool port(const std::string &port, FleetServer::Options *o, std::string *err)
    {
        char *end = nullptr;
        const unsigned long n = std::strtoul(port.c_str(), &end, 10);
        if (port.empty() || *end != '\0' || n > 65535) {
            if (err) *err = "invalid --port";
            return false;
        }
        o->http.port = std::uint16_t(n);
        return true;
    }
};

int main(int argc, char **argv)
{
    updraft::io::Termination::block();   // before the server thread starts
#ifdef UPDRAFT_HAVE_POSTGRES
    updraft::db::PostgresDriver::install();
#endif
    CommandLine c = FleetServerMain::commandLine();
    FleetServer::Options o;
    std::string why;
    if (!c.parse(argc, argv, &why) || (!c.helpRequested() && !FleetServerMain::options(c, &o, &why))) {
        std::cerr << "error: " << why << " (see --help)\n";
        return 2;
    }
    if (c.helpRequested()) {
        std::cout << c.helpText();
        return 0;
    }
    FleetServer server(o);
    if (!server.start(&why)) { std::cerr << "error: " << why << "\n"; return 1; }
    std::cout << "listening on " << server.scheme() << "://" << o.http.bindAddress << ':' << server.port() << std::endl;
    if (o.reportToken.empty()) std::cerr << "note: anyone who can reach this server may send reports (--report-token)\n";
    if (o.adminToken.empty()) std::cerr << "note: /admin/fleet is off (--admin-token)\n";
    std::cerr << HousekeepingOptions::note(o.retention);
    if (!c.isSet("service")) {
        updraft::io::Termination::wait();
        return 0;
    }
    if (!updraft::base::ServiceHost::begin([] { updraft::io::Termination::request(); }, &why)) { std::cerr << "error: " << why << "\n"; return 1; }
    updraft::io::Termination::wait();
    updraft::base::ServiceHost::end(0);
    return 0;
}
