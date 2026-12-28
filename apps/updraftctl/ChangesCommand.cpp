#include "ChangesCommand.h"

#include "FleetCommand.h"
#include "FleetProfile.h"

#include "updraft/base/CommandLine.h"
#include "updraft/base/Json.h"
#include "updraft/base/Text.h"
#include "updraft/base/Url.h"
#include "updraft/fleet/ChangeWords.h"
#include "updraft/results/FleetCsv.h"

#include <algorithm>
#include <iostream>

using updraft::base::CommandLine;
using updraft::base::Json;
using updraft::fleet::ChangeWords;

namespace
{

constexpr int kOk = 0;
constexpr int kFail = 1;
constexpr int kUsage = 2;
constexpr std::int64_t kPage = 1000;
constexpr std::int64_t kMost = 100000;
const char* const kText =
    "usage: updraftctl fleet changes --server URL [--token-file FILE] [--machine ID] [--limit N] [--csv | --json]\n";

} // namespace

int ChangesCommand::bad(const std::string& why)
{
    std::cerr << "error: " << why << "\n" << kText;
    return kUsage;
}

CommandLine ChangesCommand::options()
{
    CommandLine line("updraftctl fleet changes", "What changed on machines, the newest first");

    line.add({ "server", "url", "Fleet server base URL", "" })
        .add(
            {
                "token-file", "file",
                "File with the admin token, - = standard input (or UPDRAFT_FLEET_TOKEN; without one, your sign-in from fleet login)",
                ""
            })
        .add({ "machine", "id", "Only this machine", "" })
        .add({ "limit", "number", "At most this many", "200" })
        .add({ "csv", "", "Print CSV", "" })
        .add({ "json", "", "Print JSON", "" });
    return line;
}

std::optional<int> ChangesCommand::readArguments(const std::vector<std::string>& args, CommandLine* line,
                                                 std::int64_t* limit)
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

    if (line->isSet("csv") && line->isSet("json"))
    {
        return bad("--csv or --json, not both");
    }

    if (!updraft::base::Text::toInt64(line->value("limit"), limit) || *limit < 1 || *limit > kMost)
    {
        return bad("--limit must be a number from 1 to " + std::to_string(kMost));
    }

    return std::nullopt;
}

std::optional<Json> ChangesCommand::fetch(const CommandLine& line, std::int64_t limit, std::string* why)
{
    const std::string server = line.value("server");
    const std::string token = FleetCommand::tokenFor(server, line.value("token-file"));
    const std::string machine =
        line.isSet("machine") ? "&machine=" + updraft::base::Url::percentEncode(line.value("machine")) : std::string();
    std::int64_t before = 0;
    Json all = Json::Array{};

    for (bool more = true; more && std::int64_t(all.size()) < limit;)
    {
        const auto answer = FleetCommand::call(
            server, token, "GET",
            "/admin/changes?limit=" + std::to_string(std::min(kPage, limit - std::int64_t(all.size()))) +
                (before > 0 ? "&before=" + std::to_string(before) : std::string()) + machine,
            {}, why);

        if (!answer)
        {
            return std::nullopt;
        }

        for (const Json& change : (*answer)["changes"].array())
        {
            all.push(change);
            before = change["id"].asInt();
        }

        more = (*answer)["more"].asBool() && (*answer)["changes"].size() > 0;
    }

    return all;
}

void ChangesCommand::print(const Json& all)
{
    for (const Json& change : all.array())
    {
        std::cout << change["at"].asString() << "  " << change["name"].asString() << "  "
                  << ChangeWords::name(change["item"].asString()) << ": "
                  << ChangeWords::text(change["item"].asString(), change["before"].asString(),
                                       change["after"].asString())
                  << "\n";
    }

    if (all.size() == 0)
    {
        std::cout << "no changes\n";
    }
}

int ChangesCommand::run(const std::vector<std::string>& args)
{
    CommandLine line = options();
    std::int64_t limit = 0;

    if (const auto code = readArguments(args, &line, &limit))
    {
        return *code;
    }

    std::string why;
    const auto all = fetch(line, limit, &why);

    if (!all)
    {
        std::cerr << "error: " << why << "\n";
        return kFail;
    }

    if (line.isSet("csv"))
    {
        std::cout << updraft::results::FleetCsv::changes(*all);
        return kOk;
    }

    if (line.isSet("json"))
    {
        std::cout << Json().set("changes", *all).dump() << "\n";
        return kOk;
    }

    print(*all);
    return kOk;
}
