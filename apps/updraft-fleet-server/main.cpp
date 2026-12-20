// updraft-fleet-server: collects the agents' fleet reports and answers `updraftctl fleet status`. Links no Qt.
//
//   updraft-fleet-server --port 8444 --data fleet.sqlite --report-token AGENTS --admin-token ADMIN [--tls cert.pem --tls-key key.pem]
//
// The first line on stdout is "listening on <scheme>://<address>:<port>" (tests start it with --port 0 and read it).
// SIGINT or SIGTERM stops it cleanly: open requests end, the database is closed.
#include "FleetServer.h"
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
        c.add({"db-url", "url", "Database url: sqlite:///path/file.db or postgres://user:pw@host/db (overrides --data).", ""})
            .add({"bind", "address", "Address to listen on (default 127.0.0.1).", "127.0.0.1"})
            .add({"port", "port", "Port (0 = any free port).", "8444"})
            .add({"data", "file", "SQLite file for the reports (default: in memory).", ""})
            .add({"report-token", "token", "Agents must send this bearer token (agent config report.token).", ""})
            .add({"admin-token", "token", "Enables /admin/fleet for requests with this bearer token.", ""})
            .add({"tls", "cert", "Serve HTTPS with this PEM certificate (and --tls-key).", ""})
            .add({"tls-key", "key", "PEM private key for --tls.", ""});
        return c;
    }

    // The options from a parsed command line; false and *err for a bad port or half a TLS pair.
    static bool options(const CommandLine &c, FleetServer::Options *o, std::string *err)
    {
        const std::string port = c.value("port");
        char *end = nullptr;
        const unsigned long n = std::strtoul(port.c_str(), &end, 10);
        if (port.empty() || *end != '\0' || n > 65535) { *err = "invalid --port"; return false; }
        if (c.isSet("tls") != c.isSet("tls-key")) { *err = "--tls and --tls-key go together"; return false; }
        o->http.bindAddress = c.value("bind");
        o->http.port = std::uint16_t(n);
        o->http.tlsCert = c.value("tls");
        o->http.tlsKey = c.value("tls-key");
        o->http.maxRequest = 4 * 1024 * 1024;   // a report batch may carry 20 chunks of script output
        o->dataFile = c.value("data");
        o->dbUrl = c.value("db-url");
        o->reportToken = c.value("report-token");
        o->adminToken = c.value("admin-token");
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
    updraft::io::Termination::wait();
    return 0;
}
