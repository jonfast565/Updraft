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
#include "FleetServerMain.h"

int main(int argc, char** argv)
{
    return FleetServerMain::main(argc, argv);
}
