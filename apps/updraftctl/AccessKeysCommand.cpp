#include "AccessKeysCommand.h"
#include "Fleet.h"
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

constexpr int kOk = 0, kFail = 1, kUsage = 2;
const char* const kPath = "/admin/access-keys";
const char* const kText =
    "usage: updraftctl fleet access-keys --server URL [--make NAME [--scope read|private|change|approve|run ...] [--days N] | --end ID] [--json]\n"
    "Your sign-in is needed (updraftctl fleet login). --make asks for your password, or reads it from standard input.\n";

int bad(const std::string& why)
{
    std::cerr << "error: " << why << "\n" << kText;
    return kUsage;
}

int fail(const std::string& why)
{
    std::cerr << "error: " << why << "\n";
    return kFail;
}

std::string joined(const Json& list)
{
    std::string out;

    for (const Json& one : list.array())
    {
        out += (out.empty() ? "" : ",") + one.asString();
    }

    return out;
}

void print(const Json& k)
{
    const std::string& used = k["last_used"].asString();
    const std::string signedIn =
        k["client"].asString().empty() ? std::string() : "  signed in, back to " + k["back_to"].asString();
    std::cout << k["id"].asString() << "  " << k["name"].asString() << "  " << k["user"].asString() << "  "
              << joined(k["scopes"]) << "  " << (k["ended"].asBool() ? "ended " : "until ") << k["expires"].asString()
              << "  " << (used.empty() ? "never used" : "used " + used) << signedIn << "\n";
}

int make(const CommandLine& p, const std::string& server, const std::string& token)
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

} // namespace

int AccessKeysCommand::run(const std::vector<std::string>& args)
{
    CommandLine p(
        "updraftctl fleet access-keys",
        "Keys that let a program, such as an AI client, use the fleet server's /mcp in your name. Without --make or --end: yours, and for an admin everybody's, with the programs that were connected by signing in");
    p.add({ "server", "url", "Fleet server base URL", "" })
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

    if (p.isSet("make") && p.isSet("end"))
    {
        return bad("--make or --end, not both");
    }

    if (!p.isSet("make") && (p.isSet("scope") || p.isSet("days")))
    {
        return bad("--scope and --days go with --make");
    }

    const std::string server = p.value("server"), token = FleetCommand::tokenFor(server, {});

    if (p.isSet("make"))
    {
        return make(p, server, token);
    }

    if (p.isSet("end"))
    {
        const std::string id = p.value("end");

        if (id.empty() || !std::all_of(id.begin(), id.end(),
                                       [](unsigned char c)
                                       {
                                           return std::isalnum(c) || c == '-' || c == '_';
                                       }))
        {
            return bad("\"" + id + "\" is not the id of an access key");
        }

        if (!FleetCommand::call(server, token, "DELETE", kPath + ("/" + id), {}, &why))
        {
            return fail(why);
        }

        std::cout << "ended\n";
        return kOk;
    }

    const auto all = FleetCommand::call(server, token, "GET", kPath, {}, &why);

    if (!all)
    {
        return fail(why);
    }

    if (p.isSet("json"))
    {
        std::cout << all->dump() << "\n";
        return kOk;
    }

    for (const Json& k : (*all)["keys"].array())
    {
        print(k);
    }

    if ((*all)["keys"].size() == 0)
    {
        std::cout << "there are no access keys\n";
    }

    if (!(*all)["mcp"].asBool())
    {
        std::cerr << "note: this server was started without --mcp, so no key works\n";
    }
    else if (!(*all)["on"].asBool())
    {
        std::cerr << "note: an admin has switched access keys off, so none works\n";
    }
    else if (const std::string at = updraft::base::Url::forCommand((*all)["sign_in_at"].asString());
             !at.empty()) // the server's word
    {
        std::cerr << "note: without a key, a program can sign you in at " << at
                  << ", such as: claude mcp add --transport http updraft \"" << at << "\"\n";
    }

    return kOk;
}
