// +--------------------------------------------------------------------------------------------------+
// | File:        FleetServerMain.h                                                                   |
// | Description: Turns the fleet server's config file and command line into options, then runs the   |
// |              server.                                                                             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "FleetServer.h"
#include "updraft/base/CommandLine.h"

#include <cstdlib>
#include <iostream>

class FleetServerMain
{
public:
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
    static bool readPort(const std::string& text, int* port);
};
