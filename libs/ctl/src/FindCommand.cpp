#include "FindCommand.h"

#include "updraft/base/Json.h"
#include "updraft/fleet_client/ServerText.h"
#include "updraft/fleet_setup/OwnServer.h"
#include "updraft/keys/KnownFleet.h"
#include "updraft/model/KeyFingerprint.h"

#include <iostream>

using updraft::base::CommandLine;
using updraft::base::Json;
using updraft::fleet_client::ServerText;
using updraft::fleet_find::FleetFinder;
using updraft::keys::KnownFleet;

namespace
{

const char* const kUsage =
    "usage: updraftctl fleet find [--json]          the fleet servers on this network\n"
    "       updraftctl fleet find --server URL      that server has another address by now: find it, and go there from now on\n"
    "Only a server of the fleet whose root certificate this computer has (updraftctl fleet trust) is proven.\n";

}

void FindCommand::goWhereFound()
{
    updraft::fleet_setup::OwnServer::goDirect(updraft::fleet_setup::OwnServer::usualFolder());
    FleetFinder(FleetFinder::systemFile(), KnownFleet::shared()).restore();
}

int FindCommand::run(const std::vector<std::string>& args)
{
    FleetFinder finder(FleetFinder::systemFile(), KnownFleet::shared());

    finder.restore(); // what is kept is written as a whole
    return run(args, finder, std::cout, std::cerr);
}

int FindCommand::run(const std::vector<std::string>& args, FleetFinder& finder, std::ostream& out, std::ostream& err)
{
    CommandLine line("updraftctl fleet find", "Finds fleet servers on this network");

    line.add({ "server", "url", "The address of a server that doesn't answer there any more", "" })
        .add({ "json", "", "Print JSON", "" });

    std::string why;
    if (!line.parse(args, &why) || !line.positional().empty())
    {
        err << (why.empty() ? std::string() : "error: " + why + "\n") << kUsage;
        return 2;
    }

    if (line.isSet("help"))
    {
        out << kUsage;
        return 0;
    }

    return line.isSet("server") ? seek(finder, line.value("server"), out, err) : list(finder, line.isSet("json"), out);
}

int FindCommand::list(FleetFinder& finder, bool json, std::ostream& out)
{
    Json all = Json::Array{};
    const auto found = finder.look();

    for (const FleetFinder::Found& one : found)
    {
        const std::string name = ServerText::line(one.name);

        if (one.proven)
        {
            finder.worked(one.url); // it proved itself: what it needs is kept for the next command
        }

        if (json)
        {
            all.push(Json().set("name", name).set("url", one.url).set("fleet", one.fleet).set("proven", one.proven));
            continue;
        }

        out << one.url << "  " << name << "  "
            << (one.proven ? std::string("your fleet")
                           : "not proven, says its root is " + updraft::KeyFingerprint::shortForm(one.fleet))
            << "\n";
    }

    if (json)
    {
        out << all.dump(2) << "\n";
    }
    else if (found.empty())
    {
        out << "no fleet server answered on this network\n";
    }

    return found.empty() ? 1 : 0;
}

int FindCommand::seek(FleetFinder& finder, const std::string& server, std::ostream& out, std::ostream& err)
{
    if (KnownFleet::shared().trust().home().empty())
    {
        err << "error: this computer knows no fleet: updraftctl fleet trust ROOT.pem\n";
        return 1;
    }

    if (!finder.seek(server))
    {
        err << "error: no server of your fleet answered on this network\n";
        return 1;
    }

    finder.worked(server);

    const std::string place = finder.placeOf(server);

    out << (place.empty() ? server + " is where it was" : server + " is now at " + place) << "\n";
    return 0;
}
