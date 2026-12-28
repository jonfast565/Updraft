#include "AccessKeysCommand.h"

#include "FleetCommand.h"
#include "FleetProfile.h"

#include "updraft/base/CommandLine.h"
#include "updraft/base/Json.h"
#include "updraft/base/SecretPrompt.h"
#include "updraft/base/Text.h"
#include "updraft/base/Url.h"

#include <algorithm>
#include <cctype>
#include <iostream>

using updraft::base::CommandLine;
using updraft::base::Json;
using updraft::base::Text;

namespace
{

constexpr int kOk = 0;
constexpr int kFail = 1;
constexpr int kUsage = 2;
const char* const kPath = "/admin/access-keys";
const char* const kText =
    "usage: updraftctl fleet access-keys --server URL [--make NAME [--scope read|private|change|approve|run ...] [--days N] | --end ID] [--json]\n"
    "Your sign-in is needed (updraftctl fleet login). --make asks for your password, or reads it from standard input.\n";

} // namespace

int AccessKeysCommand::bad(const std::string& why)
{
    std::cerr << "error: " << why << "\n" << kText;
    return kUsage;
}

int AccessKeysCommand::fail(const std::string& why)
{
    std::cerr << "error: " << why << "\n";
    return kFail;
}

std::string AccessKeysCommand::joined(const Json& list)
{
    std::string out;

    for (const Json& one : list.array())
    {
        out += (out.empty() ? "" : ",") + one.asString();
    }

    return out;
}

void AccessKeysCommand::print(const Json& k)
{
    const std::string& used = k["last_used"].asString();
    const std::string signedIn =
        k["client"].asString().empty() ? std::string() : "  signed in, back to " + k["back_to"].asString();

    std::cout << k["id"].asString() << "  " << k["name"].asString() << "  " << k["user"].asString() << "  "
              << joined(k["scopes"]) << "  " << (k["ended"].asBool() ? "ended " : "until ") << k["expires"].asString()
              << "  " << (used.empty() ? "never used" : "used " + used) << signedIn << "\n";
}

int AccessKeysCommand::make(const CommandLine& p, const std::string& server, const std::string& token)
{
    std::int64_t days = 0;

    if (!Text::toInt64(p.value("days"), &days) || days < 1 || days > 366)
    {
        return bad("--days is a number from 1 to 366");
    }

    Json::Array scopes{ Json("read") }; // the server checks the name and these, and says what is wrong

    for (const std::string& s : p.values("scope"))
    {
        if (s != "read")
        {
            scopes.emplace_back(s);
        }
    }

    std::string why;
    const auto password = updraft::base::SecretPrompt::read("Your password", &why);

    if (!password)
    {
        return fail(why);
    }

    const Json body = Json()
                          .set("password", *password)
                          .set("name", p.value("make"))
                          .set("scopes", Json(std::move(scopes)))
                          .set("days", days);
    const auto made = FleetCommand::call(server, token, "POST", kPath, body.dump(), &why);

    if (!made)
    {
        return fail(why);
    }

    if (p.isSet("json"))
    {
        std::cout << made->dump() << "\n";
        return kOk;
    }

    std::cerr << "Until " << (*made)["expires"].asString() << ". It is shown only now:\n";
    std::cout << (*made)["key"].asString() << "\n"; // alone, so that it can go into a pipe
    return kOk;
}

int AccessKeysCommand::end(const std::string& id, const std::string& server, const std::string& token)
{
    const auto matches = [](unsigned char character)
    {
        return std::isalnum(character) || character == '-' || character == '_';
    };

    if (id.empty() || !std::ranges::all_of(id, matches))
    {
        return bad("\"" + id + "\" is not the id of an access key");
    }

    std::string why;
    if (!FleetCommand::call(server, token, "DELETE", kPath + ("/" + id), {}, &why))
    {
        return fail(why);
    }

    std::cout << "ended\n";
    return kOk;
}

void AccessKeysCommand::printNote(const Json& all)
{
    if (!all["mcp"].asBool())
    {
        std::cerr << "note: this server was started without --mcp, so no key works\n";
    }
    else if (!all["on"].asBool())
    {
        std::cerr << "note: an admin has switched access keys off, so none works\n";
    }
    else if (const std::string at = updraft::base::Url::forCommand(all["sign_in_at"].asString());
             !at.empty()) // the server's word
    {
        std::cerr << "note: without a key, a program can sign you in at " << at
                  << ", such as: claude mcp add --transport http updraft \"" << at << "\"\n";
    }
}

int AccessKeysCommand::list(const CommandLine& line, const std::string& server, const std::string& token)
{
    std::string why;
    const auto all = FleetCommand::call(server, token, "GET", kPath, {}, &why);

    if (!all)
    {
        return fail(why);
    }

    if (line.isSet("json"))
    {
        std::cout << all->dump() << "\n";
        return kOk;
    }

    for (const Json& key : (*all)["keys"].array())
    {
        print(key);
    }

    if ((*all)["keys"].size() == 0)
    {
        std::cout << "there are no access keys\n";
    }

    printNote(*all);
    return kOk;
}

CommandLine AccessKeysCommand::options()
{
    CommandLine line(
        "updraftctl fleet access-keys",
        "Keys that let a program, such as an AI client, use the fleet server's /mcp in your name. Without --make or --end: yours, and for an admin everybody's, with the programs that were connected by signing in");

    line.add({ "server", "url", "Fleet server base URL", "" })
        .add({ "make", "name", "Make one with this name", "" })
        .add(
            {
                "scope",
                "name",
                "What it may do, repeatable: read (always), private (scripts, output, the server's record), change (also forgets machines for good and shuts them out), approve (let the server approve; admins), run (run commands without a person, where automation was granted; admins)",
                "",
                {},
                true
            })
        .add({ "days", "n", "How long it works, at most 366", "30" })
        .add({ "end", "id", "End this one, a key or a connected program", "" })
        .add({ "json", "", "Print the server's answer", "" });
    return line;
}

std::optional<int> AccessKeysCommand::readArguments(const std::vector<std::string>& args, CommandLine* line)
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

    if (line->isSet("make") && line->isSet("end"))
    {
        return bad("--make or --end, not both");
    }

    if (!line->isSet("make") && (line->isSet("scope") || line->isSet("days")))
    {
        return bad("--scope and --days go with --make");
    }

    return std::nullopt;
}

int AccessKeysCommand::run(const std::vector<std::string>& args)
{
    CommandLine line = options();

    if (const auto code = readArguments(args, &line))
    {
        return *code;
    }

    const std::string server = line.value("server");
    const std::string token = FleetCommand::tokenFor(server, {});

    if (line.isSet("make"))
    {
        return make(line, server, token);
    }

    if (line.isSet("end"))
    {
        return end(line.value("end"), server, token);
    }

    return list(line, server, token);
}
