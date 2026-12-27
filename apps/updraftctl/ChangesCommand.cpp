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

int ChangesCommand::run(const std::vector<std::string>& args)
{
    CommandLine p("updraftctl fleet changes", "What changed on machines, the newest first");
    p.add({ "server", "url", "Fleet server base URL", "" })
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
    std::int64_t limit = 0;
    std::int64_t before = 0;

    if (!p.isSet("server"))
    {
        return bad("--server is needed");
    }

    if (p.isSet("csv") && p.isSet("json"))
    {
        return bad("--csv or --json, not both");
    }

    if (!updraft::base::Text::toInt64(p.value("limit"), &limit) || limit < 1 || limit > kMost)
    {
        return bad("--limit must be a number from 1 to " + std::to_string(kMost));
    }

    const std::string server = p.value("server");
    const std::string token = FleetCommand::tokenFor(server, p.value("token-file"));
    const std::string machine =
        p.isSet("machine") ? "&machine=" + updraft::base::Url::percentEncode(p.value("machine")) : std::string();
    Json all = Json::Array{};

    for (bool more = true; more && std::int64_t(all.size()) < limit;)
    {
        const auto r = FleetCommand::call(
            server, token, "GET",
            "/admin/changes?limit=" + std::to_string(std::min(kPage, limit - std::int64_t(all.size()))) +
                (before > 0 ? "&before=" + std::to_string(before) : std::string()) + machine,
            {}, &why);

        if (!r)
        {
            std::cerr << "error: " << why << "\n";
            return kFail;
        }

        for (const Json& c : (*r)["changes"].array())
        {
            all.push(c);
            before = c["id"].asInt();
        }

        more = (*r)["more"].asBool() && (*r)["changes"].size() > 0;
    }

    if (p.isSet("csv"))
    {
        std::cout << updraft::results::FleetCsv::changes(all);
        return kOk;
    }

    if (p.isSet("json"))
    {
        std::cout << Json().set("changes", all).dump() << "\n";
        return kOk;
    }

    for (const Json& c : all.array())
    {
        std::cout << c["at"].asString() << "  " << c["name"].asString() << "  "
                  << ChangeWords::name(c["item"].asString()) << ": "
                  << ChangeWords::text(c["item"].asString(), c["before"].asString(), c["after"].asString()) << "\n";
    }

    if (all.size() == 0)
    {
        std::cout << "no changes\n";
    }

    return kOk;
}
