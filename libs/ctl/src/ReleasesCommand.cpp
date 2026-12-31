#include "ReleasesCommand.h"

#include "FleetCommand.h"
#include "FleetProfile.h"
#include "TokenFile.h"
#include "updraft/base/CommandLine.h"
#include "updraft/base/SecretPrompt.h"

#include <chrono>
#include <iostream>
#include <thread>

using updraft::base::CommandLine;
using updraft::base::Json;

namespace
{

const char* const kReleases = "usage: updraftctl fleet releases --server URL [--check] [--json]\n";
const char* const kToken = "usage: updraftctl fleet github-token --server URL [--token-file FILE | --forget]\n";
constexpr auto kLongest = std::chrono::minutes(30); // that --check waits

// Reads the options; an exit code when that was all.
std::optional<int> read(CommandLine* line, const std::vector<std::string>& args, const char* usage)
{
    std::string why;
    if (!line->parse(args, &why))
    {
        std::cerr << "error: " << why << "\n" << usage;
        return 2;
    }

    if (line->helpRequested())
    {
        std::cout << usage << "\n" << line->helpText();
        return 0;
    }

    FleetProfile::fill(line);

    if (!line->isSet("server"))
    {
        std::cerr << usage;
        return 2;
    }

    return std::nullopt;
}

}

int ReleasesCommand::fail(const std::string& why)
{
    std::cerr << "error: " << why << "\n";
    return 1;
}

bool ReleasesCommand::isBusy(const Json& answer)
{
    for (const Json& one : answer["followed"].array())
    {
        if (one["busy"].asBool())
        {
            return true;
        }
    }

    return false;
}

std::string ReleasesCommand::standing(const Json& followed)
{
    const Json& newest = followed["newest"];
    const std::string version =
        newest["version"].asString().empty() ? newest["tag"].asString() : newest["version"].asString();

    if (const Json& coming = followed["coming"]; coming.isObject())
    {
        return coming["version"].asString() + " is coming, " + std::to_string(coming["have"].asInt()) + " of " +
               std::to_string(coming["size"].asInt()) + " bytes";
    }

    if (const std::string problem = followed["problem"].asString(); !problem.empty())
    {
        return problem;
    }

    if (!newest.isObject())
    {
        return followed.contains("looked") ? "no release yet" : "not looked at yet";
    }

    const std::string state = newest["state"].asString();

    return state == "taken"     ? version + " is in the library"
           : state == "removed" ? version + " was removed from the library"
           : state == "refused" ? version + " can't be used: " + newest["why"].asString()
                                : version + " isn't ready: " + newest["why"].asString();
}

void ReleasesCommand::print(const Json& answer)
{
    for (const Json& one : answer["releases"].array())
    {
        const std::string problem = one["problem"].asString();
        const std::string version = one["version"].asString();

        std::cout << one["product"].asString() << " " << (version.empty() ? one["tag"].asString() : version)
                  << (!problem.empty()       ? "  can't be used: " + problem
                      : one["used"].asBool() ? "  in use"
                                             : std::string())
                  << "\n";
    }

    if (answer["releases"].size() == 0)
    {
        std::cout << "no releases yet\n";
    }

    if (answer["followed"].size() > 0)
    {
        std::cout << "\nfetched from GitHub:\n";
    }

    for (const Json& one : answer["followed"].array())
    {
        std::cout << one["package"].asString() << "  " << one["repository"].asString() << "\n    " << standing(one)
                  << "\n";
    }
}

int ReleasesCommand::releases(const std::vector<std::string>& args)
{
    CommandLine line("updraftctl fleet releases", "The releases in the fleet server's library");

    line.add({ "server", "url", "Fleet server base URL", "" })
        .add({ "check", "", "Look on GitHub now for the packages that come from there, and wait for it", "" })
        .add({ "json", "", "Print JSON", "" });

    if (const auto code = read(&line, args, kReleases))
    {
        return *code;
    }

    const std::string server = line.value("server");
    const std::string token = FleetCommand::tokenFor(server);
    std::string why;

    if (line.isSet("check") && !FleetCommand::call(server, token, "POST", "/admin/releases/check", "{}", &why))
    {
        return fail(why);
    }

    const auto until = std::chrono::steady_clock::now() + kLongest;
    auto answer = FleetCommand::call(server, token, "GET", "/admin/releases", {}, &why);

    while (line.isSet("check") && answer && isBusy(*answer) && std::chrono::steady_clock::now() < until)
    {
        std::this_thread::sleep_for(std::chrono::milliseconds(500));
        answer = FleetCommand::call(server, token, "GET", "/admin/releases", {}, &why);
    }

    if (!answer)
    {
        return fail(why);
    }

    if (line.isSet("json"))
    {
        std::cout << answer->dump() << "\n";
    }
    else
    {
        print(*answer);
    }

    return 0;
}

int ReleasesCommand::githubToken(const std::vector<std::string>& args)
{
    CommandLine line("updraftctl fleet github-token",
                     "The token the fleet server reads releases on GitHub with; only private repositories need one");

    line.add({ "server", "url", "Fleet server base URL", "" })
        .add({ "token-file", "file", "File with the token, - = standard input (default: you are asked)", "" })
        .add({ "forget", "", "Remove it from the server", "" });

    if (const auto code = read(&line, args, kToken))
    {
        return *code;
    }

    if (line.isSet("forget") && line.isSet("token-file"))
    {
        std::cerr << kToken;
        return 2;
    }

    const std::string server = line.value("server");
    std::string why;
    std::optional<std::string> token = std::string();

    if (line.isSet("token-file"))
    {
        token = TokenFile::text(line.value("token-file"));
    }
    else if (!line.isSet("forget"))
    {
        token = updraft::base::SecretPrompt::read("GitHub token for " + server, &why);
    }

    if (!token)
    {
        return fail(why);
    }

    if (token->empty() && !line.isSet("forget"))
    {
        return fail("that is no token; to remove the one there is, use --forget");
    }

    const auto answer = FleetCommand::call(server, FleetCommand::tokenFor(server), "PUT", "/admin/releases/source",
                                           Json().set("token", *token).dump(), &why);

    if (!answer)
    {
        return fail(why);
    }

    std::cout << ((*answer)["token_set"].asBool() ? "saved on the server\n" : "removed\n");
    return 0;
}
