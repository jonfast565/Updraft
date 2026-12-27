#include "AlertsCommand.h"

#include "FleetCommand.h"
#include "FleetProfile.h"

#include "updraft/base/CommandLine.h"
#include "updraft/base/Json.h"
#include "updraft/base/Text.h"

#include <iostream>

using updraft::base::CommandLine;
using updraft::base::Json;

namespace
{

constexpr int kOk = 0;
constexpr int kFail = 1;
constexpr int kUsage = 2;
const char* const kText =
    "usage: updraftctl fleet alerts --server URL [--token-file FILE] [--acknowledge NUMBER ... | --acknowledge-all] [--json]\n";

} // namespace

int AlertsCommand::bad(const std::string& why)
{
    std::cerr << "error: " << why << "\n" << kText;
    return kUsage;
}

int AlertsCommand::fail(const std::string& why)
{
    std::cerr << "error: " << why << "\n";
    return kFail;
}

void AlertsCommand::print(const Json& a)
{
    std::cout << a["id"].asInt() << "  " << a["name"].asString() << ": " << a["title"].asString() << "  since "
              << a["since"].asString();

    if (!a["evidence"].asString().empty())
    {
        std::cout << "  (" << a["evidence"].asString() << ")";
    }

    if (!a["acknowledged"].asString().empty())
    {
        std::cout << "  seen by " << a["acknowledged_by"].asString();
    }

    if (a["silenced"].asBool())
    {
        std::cout << "  silenced";
    }

    std::cout << "\n";
}

int AlertsCommand::run(const std::vector<std::string>& args)
{
    CommandLine line("updraftctl fleet alerts", "The open alerts of the fleet server, the newest first");
    line.add({ "server", "url", "Fleet server base URL", "" })
        .add(
            {
                "token-file", "file",
                "File with the admin token, - = standard input (or UPDRAFT_FLEET_TOKEN; without one, your sign-in from fleet login)",
                ""
            })
        .add({ "acknowledge", "number", "Say that you have seen this alert (repeatable)", "", {}, true })
        .add({ "acknowledge-all", "", "The same for all that are open", "" })
        .add({ "json", "", "Print the server's answer", "" });
    std::string why;

    if (!line.parse(args, &why))
    {
        return bad(why);
    }

    if (line.helpRequested())
    {
        std::cout << kText << "\n" << line.helpText();
        return kOk;
    }

    FleetProfile::fill(&line);

    if (!line.isSet("server"))
    {
        return bad("--server is needed");
    }

    if (line.isSet("acknowledge") && line.isSet("acknowledge-all"))
    {
        return bad("--acknowledge or --acknowledge-all, not both");
    }

    Json ids = Json::Array{};

    for (const std::string& n : line.values("acknowledge"))
    {
        std::int64_t id = 0;

        if (!updraft::base::Text::toInt64(n, &id) || id < 1)
        {
            return bad("\"" + n + "\" is not the number of an alert");
        }

        ids.push(id);
    }

    const std::string server = line.value("server");
    const std::string token = FleetCommand::tokenFor(server, line.value("token-file"));
    const auto all = line.isSet("acknowledge") ? std::optional(Json())
                                               : FleetCommand::call(server, token, "GET", "/admin/alerts", {}, &why);

    if (!all)
    {
        return fail(why);
    }

    if (line.isSet("acknowledge-all"))
    {
        for (const Json& a : (*all)["alerts"].array())
        {
            if (a["acknowledged"].asString().empty())
            {
                ids.push(a["id"].asInt());
            }
        }
    }

    if (ids.size() > 0)
    {
        const auto answer = FleetCommand::call(server, token, "POST", "/admin/alerts/acknowledge",
                                               Json().set("alerts", ids).dump(), &why);

        if (!answer)
        {
            return fail(why);
        }

        std::cout << "acknowledged " << (*answer)["acknowledged"].asInt() << " of " << ids.size() << "\n";
        return (*answer)["acknowledged"].asInt() > 0 ? kOk : kFail;
    }

    if (line.isSet("json"))
    {
        std::cout << all->dump() << "\n";
        return kOk;
    }

    for (const Json& a : (*all)["alerts"].array())
    {
        print(a);
    }

    if ((*all)["alerts"].size() == 0)
    {
        std::cout << ((*all)["on"].asBool()
                          ? "no open alerts\n"
                          : "no open alerts: the server raises none (Settings, Alerts in the console)\n");
    }

    if ((*all)["stuck"].asBool())
    {
        std::cerr << "warning: the server can't send its alerts\n";
    }

    return kOk;
}
