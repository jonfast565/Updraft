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

void AlertsCommand::printAll(const Json& all)
{
    for (const Json& alert : all["alerts"].array())
    {
        print(alert);
    }

    if (all["alerts"].size() == 0)
    {
        std::cout << (all["on"].asBool()
                          ? "no open alerts\n"
                          : "no open alerts: the server raises none (Settings, Alerts in the console)\n");
    }

    if (all["stuck"].asBool())
    {
        std::cerr << "warning: the server can't send its alerts\n";
    }
}

CommandLine AlertsCommand::options()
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
    return line;
}

std::optional<int> AlertsCommand::readArguments(const std::vector<std::string>& args, CommandLine* line)
{
    std::string why;
    if (!line->parse(args, &why))
    {
        return bad(why);
    }

    if (line->helpRequested())
    {
        std::cout << kText << "\n" << line->helpText();
        return kOk;
    }

    FleetProfile::fill(line);

    if (!line->isSet("server"))
    {
        return bad("--server is needed");
    }

    if (line->isSet("acknowledge") && line->isSet("acknowledge-all"))
    {
        return bad("--acknowledge or --acknowledge-all, not both");
    }

    return std::nullopt;
}

void AlertsCommand::addUnseen(const Json& all, Json* ids)
{
    for (const Json& alert : all["alerts"].array())
    {
        if (alert["acknowledged"].asString().empty())
        {
            ids->push(alert["id"].asInt());
        }
    }
}

int AlertsCommand::acknowledge(const Json& ids, const std::string& server, const std::string& token)
{
    std::string why;
    const auto answer =
        FleetCommand::call(server, token, "POST", "/admin/alerts/acknowledge", Json().set("alerts", ids).dump(), &why);

    if (!answer)
    {
        return fail(why);
    }

    std::cout << "acknowledged " << (*answer)["acknowledged"].asInt() << " of " << ids.size() << "\n";
    return (*answer)["acknowledged"].asInt() > 0 ? kOk : kFail;
}

int AlertsCommand::run(const std::vector<std::string>& args)
{
    CommandLine line = options();

    if (const auto code = readArguments(args, &line))
    {
        return *code;
    }

    Json ids = Json::Array{};

    for (const std::string& number : line.values("acknowledge"))
    {
        std::int64_t id = 0;

        if (!updraft::base::Text::toInt64(number, &id) || id < 1)
        {
            return bad("\"" + number + "\" is not the number of an alert");
        }

        ids.push(id);
    }

    const std::string server = line.value("server");
    const std::string token = FleetCommand::tokenFor(server, line.value("token-file"));
    std::string why;
    const auto all = line.isSet("acknowledge") ? std::optional(Json())
                                               : FleetCommand::call(server, token, "GET", "/admin/alerts", {}, &why);

    if (!all)
    {
        return fail(why);
    }

    if (line.isSet("acknowledge-all"))
    {
        addUnseen(*all, &ids);
    }

    if (ids.size() > 0)
    {
        return acknowledge(ids, server, token);
    }

    if (line.isSet("json"))
    {
        std::cout << all->dump() << "\n";
        return kOk;
    }

    printAll(*all);
    return kOk;
}
