// +--------------------------------------------------------------------------------------------------+
// | File:        FleetServerMain.h                                                                   |
// | Description: Turns the fleet server's config file and command line into options, then runs the   |
// |              server.                                                                             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-29                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "FleetServer.h"
#include "updraft/base/CommandLine.h"

#include <cstdlib>
#include <iostream>
#include <optional>

class FleetServerMain
{
public:
    static int main(int argc, char** argv);

    static updraft::base::CommandLine commandLine();

    // The options: the config file's, then the command line's over them; false and *err for a bad file, a bad port
    // or half a TLS pair.
    static bool options(const updraft::base::CommandLine& c, FleetServer::Options* o, std::string* err);

    // Windows throws away what a service writes, the reason it didn't start included: it goes to a file beside the
    // settings.
    static void keepOutput(const updraft::base::CommandLine& c);

    static bool updates(const updraft::base::CommandLine& c, UpdateFolder::Options* o, std::string* err);

    static bool uploads(const updraft::base::CommandLine& c, FleetServer::Options* o, std::string* err);

    static void defaults(const updraft::base::CommandLine& c, FleetServer::Options* o)
    {
        port(c.value("port"), o, nullptr);
        o->http.bindAddress = c.value("bind");
        o->http.maxRequest = 4 * 1024 * 1024; // a report batch may carry 20 chunks of script output
    }

    static void sayWhereUpdatesAre(const FleetServer::Options& o, const FleetServer& server);

    static void sayWhereOldClientsGo(const FleetServer& server)
    {
        if (server.oldClientsPort())
        {
            std::cout << "old clients on http://" << server.updates().bind() << ':' << server.oldClientsPort()
                      << std::endl;
        }
    }

    static void notes(const FleetServer::Options& o, FleetServer& server);

    static bool port(const std::string& port, FleetServer::Options* o, std::string* err);

private:
    static std::optional<int> read(int argc, char** argv, FleetServer::Options* options, bool* asService);
    static int serve(const FleetServer::Options& options, bool asService);
    static void sayWhereItListens(const FleetServer::Options& options, FleetServer& server);
    static int runAsService();
    static void noteAddress(const FleetServer::Options& options, const FleetServer& server);
    static void takeTexts(const updraft::base::CommandLine& c, FleetServer::Options* o);
    static void takeSwitches(const updraft::base::CommandLine& c, FleetServer::Options* o);
    static bool readAdminToken(const updraft::base::CommandLine& c, FleetServer::Options* o, std::string* err);
    static bool readProxies(const updraft::base::CommandLine& c, FleetServer::Options* o, std::string* err);
    static bool readPorts(const updraft::base::CommandLine& c, FleetServer::Options* o, std::string* err);
    static bool fitTogether(const updraft::base::CommandLine& c, const FleetServer::Options& o, std::string* err);
    static bool readPort(const std::string& text, int* port);
};
