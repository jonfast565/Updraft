#include "SchedulesCommand.h"

#include "FleetCommand.h"
#include "FleetProfile.h"

#include "updraft/base/CommandLine.h"
#include "updraft/base/LocalTime.h"
#include "updraft/base/Text.h"
#include "updraft/base/Time.h"
#include "updraft/fleet/TaskSchedule.h"

#include <iostream>

using updraft::base::CommandLine;
using updraft::base::Json;
using updraft::base::LocalTime;
using updraft::base::Time;
using updraft::fleet::TaskSchedule;

namespace
{

const char* const kText = "usage: updraftctl fleet schedules --server URL [--token-file FILE] [--ended] [--json]\n";

}

std::string SchedulesCommand::machines(const Json& counts)
{
    std::vector<std::string> out;

    for (const auto& [key, word] :
    {
        std::pair{ "scheduled", "active" },
        { "paused", "paused" },
        { "stopped", "stopped" },
        { "ended", "ended" },
        { "refused", "refused" },
        { "silent", "not answered" }
    })
    {
        if (const auto count = counts[key].asInt(); count > 0)
        {
            out.push_back(std::to_string(count) + " " + word);
        }
    }

    return out.empty() ? "no machine yet" : updraft::base::Text::join(out, ", ");
}

// One this version can't read is listed all the same: it runs.
std::string SchedulesCommand::line(const Json& o)
{
    const auto now = Time::now();
    const auto issued = Time::parseIso(o["issued"].asString());
    TaskSchedule schedule;
    std::string why;
    const bool readable = issued && TaskSchedule::read(o["schedule"], *issued, &schedule, &why);
    const auto next = readable && o["active"].asBool() ? schedule.next(now, *issued) : std::nullopt;
    std::string out = o["id"].asString() + "  " + o["name"].asString() + "\n    " +
                      (readable ? schedule.describe() : "times this version can't read") + "\n    " +
                      machines(o["machines"]);

    if (next)
    {
        out += "\n    next " + LocalTime::text(*next) + ", by each machine's own clock";
    }

    if (const auto failed = o["last"]["failed"].asInt(); failed > 0)
    {
        out += "\n    the latest run failed on " + std::to_string(failed);
    }

    return out + "\n";
}

int SchedulesCommand::run(const std::vector<std::string>& args)
{
    CommandLine commandLine("updraftctl fleet schedules", "The scripts that run by themselves");

    commandLine.add({ "server", "url", "Fleet server base URL", "" })
        .add(
            {
                "token-file", "file",
                "File with the admin token, - = standard input (or UPDRAFT_FLEET_TOKEN; without one, your sign-in from fleet login)",
                ""
            })
        .add({ "ended", "", "Those that have ended", "" })
        .add({ "json", "", "Print JSON", "" });

    std::string why;

    if (!commandLine.parse(args, &why))
    {
        std::cerr << "error: " << why << "\n" << kText;
        return 2;
    }

    if (commandLine.helpRequested())
    {
        std::cout << kText << "\n" << commandLine.helpText();
        return 0;
    }

    FleetProfile::fill(&commandLine);

    if (!commandLine.isSet("server"))
    {
        std::cerr << kText;
        return 2;
    }

    const std::string server = commandLine.value("server");
    const auto answer =
        FleetCommand::call(server, FleetCommand::tokenFor(server, commandLine.value("token-file")), "GET",
                           commandLine.isSet("ended") ? "/admin/schedules?ended=1" : "/admin/schedules", {}, &why);

    if (!answer)
    {
        std::cerr << "error: " << why << "\n";
        return 1;
    }

    if (commandLine.isSet("json"))
    {
        std::cout << answer->dump() << "\n";
        return 0;
    }

    for (const Json& o : (*answer)["schedules"].array())
    {
        std::cout << line(o);
    }

    if ((*answer)["schedules"].size() == 0)
    {
        std::cout << (commandLine.isSet("ended") ? "none has ended\n" : "no script runs by itself\n");
    }

    return 0;
}
