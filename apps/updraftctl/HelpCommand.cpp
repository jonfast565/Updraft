#include "HelpCommand.h"

#include "FleetCommand.h"
#include "FleetProfile.h"

#include "updraft/base/CommandLine.h"
#include "updraft/base/Json.h"
#include "updraft/base/Text.h"
#include "updraft/fleet/AccountChange.h"
#include "updraft/model/ApproverLabel.h"
#include "updraft/model/HelpRequest.h"

#include <iostream>

using updraft::ApproverLabel;
using updraft::base::CommandLine;
using updraft::base::Json;
using updraft::base::Text;

namespace
{

constexpr int kOk = 0;
constexpr int kFail = 1;
constexpr int kUsage = 2;
const char* const kText =
    "usage: updraftctl fleet help --server URL [--token-file FILE] [--closed] [--take NUMBER | --close NUMBER] [--json]\n";

} // namespace

int HelpCommand::bad(const std::string& why)
{
    std::cerr << "error: " << why << "\n" << kText;
    return kUsage;
}

int HelpCommand::fail(const std::string& why)
{
    std::cerr << "error: " << why << "\n";
    return kFail;
}

// What somebody wrote elsewhere, line by line: a terminal must not act on it.
void HelpCommand::line(const std::string& text)
{
    std::cout << ApproverLabel::revealed(Text::replaceAll(text, "\n", " ")) << "\n";
}

void HelpCommand::print(const Json& r)
{
    const Json& request = r["request"];
    const std::string& by = r["by"].asString();

    line(std::to_string(r["number"].asInt()) + "  " + r["machine"].asString() + "  " +
         updraft::HelpRequest::subjectText(request["subject"].asString()) + "  since " + r["received"].asString() +
         "  " + r["state"].asString() + (by.empty() ? "" : " by " + by));

    if (const Json& rights = request["rights"]; rights.isObject())
    {
        line("    wants to be administrator: " + rights["account"].asString() + ", for " +
             updraft::fleet::AccountChange::howLong(int(rights["minutes"].asInt())));
    }

    for (const std::string& l : Text::split(request["note"].asString(), '\n'))
    {
        if (!l.empty())
        {
            line("    " + l);
        }
    }

    for (const Json& p : request["problems"].array())
    {
        line("    - " + p["at"].asString() + "  " + p["text"].asString());
    }
}

CommandLine HelpCommand::options()
{
    CommandLine line(
        "updraftctl fleet help",
        "Who asked for help at a machine, the newest first. Answer with: updraftctl fleet push message, or allow it with: push local-account --op admin");

    line.add({ "server", "url", "Fleet server base URL", "" })
        .add(
            {
                "token-file", "file",
                "File with the admin token, - = standard input (or UPDRAFT_FLEET_TOKEN; without one, your sign-in from fleet login)",
                ""
            })
        .add({ "closed", "", "Those that are closed, too", "" })
        .add({ "take", "number", "Say that you look after this one", "" })
        .add({ "close", "number", "It is done", "" })
        .add({ "json", "", "Print the server's answer", "" });
    return line;
}

std::optional<int> HelpCommand::readArguments(const std::vector<std::string>& args, CommandLine* line)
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

    if (line->isSet("take") && line->isSet("close"))
    {
        return bad("--take or --close, not both");
    }

    return std::nullopt;
}

int HelpCommand::change(const CommandLine& line, const std::string& server, const std::string& token)
{
    std::string why;
    const std::string number = line.value(line.isSet("take") ? "take" : "close");
    const std::string state = line.isSet("take") ? "taken" : "closed";
    std::int64_t id = 0;

    if (!Text::toInt64(number, &id) || id < 1)
    {
        return bad("\"" + number + "\" is not the number of a request");
    }

    if (!FleetCommand::call(server, token, "POST", "/admin/help/" + std::to_string(id),
                            Json().set("state", state).dump(), &why))
    {
        return fail(why);
    }

    std::cout << state << "\n";
    return kOk;
}

int HelpCommand::list(const CommandLine& line, const std::string& server, const std::string& token)
{
    std::string why;
    const std::string path = line.isSet("closed") ? "/admin/help?closed=1" : "/admin/help";
    const auto all = line.isSet("json")
                         ? FleetCommand::call(server, token, "GET", path, {}, &why)
                         : FleetCommand::callRaw(server, token, "GET", path, {}, &why); // a note has lines

    if (!all)
    {
        return fail(why);
    }

    if (line.isSet("json"))
    {
        std::cout << all->dump() << "\n";
        return kOk;
    }

    for (const Json& request : (*all)["requests"].array())
    {
        print(request);
    }

    if ((*all)["requests"].size() == 0)
    {
        std::cout << "nobody asks for help\n";
    }

    return kOk;
}

int HelpCommand::run(const std::vector<std::string>& args)
{
    CommandLine line = options();

    if (const auto code = readArguments(args, &line))
    {
        return *code;
    }

    const std::string server = line.value("server");
    const std::string token = FleetCommand::tokenFor(server, line.value("token-file"));

    return line.isSet("take") || line.isSet("close") ? change(line, server, token) : list(line, server, token);
}
