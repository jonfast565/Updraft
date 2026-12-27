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
#include "FleetServerMain.h"
#include "HousekeepingOptions.h"
#include "ServerConfig.h"
#include "SetupCommand.h"
#include "updraft/base/CommandLine.h"
#include "updraft/base/Process.h"
#include "updraft/base/SecretPrompt.h"
#include "updraft/base/ServiceHost.h"
#include "updraft/base/ServiceLog.h"
#include "updraft/base/Text.h"
#include "updraft/base/TrustedPath.h"
#include "updraft/io/Termination.h"
#include "UserCommand.h"
#ifdef UPDRAFT_HAVE_POSTGRES
#include "updraft/db_postgres/PostgresDriver.h"
#endif

#include <cstdlib>
#include <iostream>

using updraft::base::CommandLine;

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

    CommandLine line = FleetServerMain::commandLine();
    FleetServer::Options options;
    std::string why;
    const bool parsed = line.parse(argc, argv, &why);

    if (parsed)
    {
        FleetServerMain::keepOutput(line);
    }

    if (!parsed ||
        (!line.helpRequested() && !line.versionRequested() && !FleetServerMain::options(line, &options, &why)))
    {
        std::cerr << "error: " << why << " (see --help)\n";
        return 2;
    }

    if (line.answered())
    {
        return 0;
    }

    options.accounts.events = EventLog::write;
    FleetServer server(options);

    if (!server.start(&why))
    {
        std::cerr << "error: " << why << "\n";
        return 1;
    }

    std::cout << "listening on " << server.scheme() << "://" << options.http.bindAddress << ':' << server.port()
              << std::endl;

    if (server.desk().on())
    {
        std::cout << "desktop relay on " << server.desk().scheme() << "://" << options.http.bindAddress << ':'
                  << (server.desk().ownPort() ? server.desk().ownPort() : server.port()) << std::endl;
    }

    FleetServerMain::sayWhereUpdatesAre(options, server);
    FleetServerMain::sayWhereOldClientsGo(server);
    FleetServerMain::notes(options, server);
    std::cerr << HousekeepingOptions::note(options.retention);

    if (!line.isSet("service"))
    {
        updraft::io::Termination::wait();
        return 0;
    }

    const auto rule = []
    {
        updraft::io::Termination::request();
    };

    if (!updraft::base::ServiceHost::begin(rule, &why))
    {
        std::cerr << "error: " << why << "\n";
        return 1;
    }

    updraft::io::Termination::wait();
    updraft::base::ServiceHost::end(0);
    return 0;
}
