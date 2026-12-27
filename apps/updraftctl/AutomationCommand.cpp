#include "AutomationCommand.h"

#include "FleetCommand.h"
#include "FleetProfile.h"

#include "updraft/base/CommandLine.h"
#include "updraft/base/Json.h"

#include <iostream>

using updraft::base::CommandLine;
using updraft::base::Json;

namespace
{

constexpr int kOk = 0;
constexpr int kFail = 1;
constexpr int kUsage = 2;
const char* const kText = "usage: updraftctl fleet automation [stop|resume] [--json]\n";

} // namespace

int AutomationCommand::bad(const std::string& why)
{
    std::cerr << "error: " << why << "\n" << kText;
    return kUsage;
}

void AutomationCommand::print(const Json& a)
{
    if (!a.isObject())
    {
        std::cout << "off: every command needs a person\n";
        return;
    }

    std::cout << a["account"].asString() << ": ";

    if (a.contains("stopped"))
    {
        std::cout << "stopped by " << a["stopped"]["by"].asString() << ", " << a["stopped"]["at"].asString() << "\n";
    }
    else if (!a["problem"].asString().empty())
    {
        std::cout << "approves nothing: " << a["problem"].asString() << "\n";
    }
    else
    {
        std::cout << "on, " << a["last_hour"].asInt() << " of " << a["per_hour"].asInt()
                  << " commands in the last hour\n";
    }

    for (const Json& r : a["may"].array())
    {
        std::cout << "  may " << r.asString() << "\n";
    }

    for (const Json& m : a["machines"].array())
    {
        std::cout << "  on " << m.asString() << "\n";
    }
}

int AutomationCommand::run(const std::vector<std::string>& args)
{
    CommandLine p(
        "updraftctl fleet automation",
        "Whether the fleet server approves commands without a person, for AI clients. stop: at once, and what no machine has fetched yet is taken back. resume: for admins");
    p.add({ "server", "url", "Fleet server base URL", "" })
        .add(
            {
                "token-file", "file",
                "File with the admin token, - = standard input (or UPDRAFT_FLEET_TOKEN; without one, your sign-in from fleet login)",
                ""
            })
        .add({ "json", "", "Print the server's answer", "" })
        .positionals(0, 1, "[stop|resume]");
    std::string why;

    if (!p.parse(args, &why))
    {
        return bad(why);
    }

    if (p.helpRequested())
    {
        std::cout << kText << "\n" << p.helpText();
        return kOk;
    }

    FleetProfile::fill(&p);

    if (!p.isSet("server"))
    {
        return bad("--server is needed");
    }

    const auto& words = p.positional();

    if (!words.empty() && words[0] != "stop" && words[0] != "resume")
    {
        return bad("stop, resume or nothing");
    }

    const std::string server = p.value("server");
    const std::string token = FleetCommand::tokenFor(server, p.value("token-file"));
    const auto a = words.empty()
                       ? FleetCommand::call(server, token, "GET", "/admin/automation", {}, &why)
                       : FleetCommand::call(server, token, "POST", "/admin/automation/" + words[0], "{}", &why);

    if (!a)
    {
        std::cerr << "error: " << why << "\n";
        return kFail;
    }

    if (p.isSet("json"))
    {
        std::cout << a->dump() << "\n";
    }
    else
    {
        print((*a)["automation"]);
    }

    return kOk;
}
