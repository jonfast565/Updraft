#include "FleetApi.h"

#include "Admin.h"
#include "LoginCommand.h"
#include "updraft/base/CommandLine.h"
#include "updraft/base/Json.h"
#include "updraft/base/Text.h"
#include "updraft/base/Url.h"
#include "updraft/fleet_client/ServerText.h"

#include <algorithm>
#include <cstdlib>
#include <iostream>
#include <map>
#include <optional>
#include <string>
#include <vector>

using updraft::base::CommandLine;
using updraft::base::Json;
using updraft::base::Text;
using updraft::fleet_client::ServerText;

namespace
{

constexpr std::size_t kShortestId = 6; // what counts as the start of a machine id

}

std::string FleetApi::tokenFor(const std::string& server)
{
    const char* env = std::getenv("UPDRAFT_FLEET_SESSION");

    return env && *env ? env : LoginCommand::savedToken(server);
}

std::optional<Json> FleetApi::summary(const std::string& server, const std::string& token, const std::string& product,
                                      const std::string& channel, int staleDays, std::string* error)
{
    std::map<std::string, std::string> q
    {
        {
            "stale_days",
            std::to_string(staleDays)
        }
    };

    if (!product.empty())
    {
        q["product"] = product;
    }

    if (!channel.empty())
    {
        q["channel"] = channel;
    }

    return Admin(server, token).call("GET", "/admin/fleet", {}, error, q);
}

// An answer that does not repeat the condition may be about every machine, so it is refused.
std::optional<Json> FleetApi::find(const std::string& server, const std::string& token, const std::string& where,
                                   std::string* error)
{
    auto answer = Admin(server, token).call("GET", "/admin/machines", {}, error, { { "where", where } });
    if (!answer || (*answer)["where"].asString() == ServerText::clean(Json(where)).asString())
    {
        return answer;
    }

    *error = "the server's answer is for another condition";

    return std::nullopt;
}

std::map<std::string, std::string> FleetApi::queryOf(const std::string& path)
{
    const std::size_t found = path.find('?');
    std::map<std::string, std::string> query;

    for (const std::string& part :
         found == std::string::npos ? std::vector<std::string>() : Text::split(path.substr(found + 1), '&'))
    {
        const std::size_t eq = part.find('=');

        query[part.substr(0, eq)] =
            eq == std::string::npos ? std::string() : updraft::base::Url::percentDecode(part.substr(eq + 1));
    }

    return query;
}

std::optional<Json> FleetApi::call(const std::string& server, const std::string& token, const std::string& method,
                                   const std::string& path, const std::string& body, std::string* error, bool* refused)
{
    const Admin admin(server, token);
    auto out = admin.call(method, path.substr(0, path.find('?')), body, error, queryOf(path));

    if (refused)
    {
        *refused = !out && admin.answered;
    }

    return out;
}

std::optional<Json> FleetApi::callRaw(const std::string& server, const std::string& token, const std::string& method,
                                      const std::string& path, const std::string& body, std::string* error)
{
    return Admin(server, token).call(method, path.substr(0, path.find('?')), body, error, queryOf(path), true);
}

bool FleetApi::isWholeId(const std::string& id)
{
    return id.size() == 32 && id.find_first_not_of("0123456789abcdef") == std::string::npos;
}

// The ids that `given` could mean: a whole id, the start of one, or a label.
std::vector<std::string> FleetApi::idsOf(const Json& machines, const std::string& given)
{
    std::vector<std::string> found;

    for (const Json& machine : machines.array())
    {
        const std::string& id = machine["id"].asString();
        const std::string& label = machine["label"].asString();

        if (id == given)
        {
            return { id };
        }

        if (label == given || (given.size() >= kShortestId && id.starts_with(given)))
        {
            found.push_back(id);
        }
    }

    return found;
}

std::optional<std::vector<std::string>> FleetApi::machineIds(const std::string& server, const std::string& token,
                                                             const std::vector<std::string>& given, std::string* error)
{
    if (std::ranges::all_of(given, isWholeId))
    {
        return given;
    }

    const auto answer = Admin(server, token).call("GET", "/admin/machines", {}, error);

    if (!answer)
    {
        return std::nullopt;
    }

    std::vector<std::string> out;

    for (const std::string& one : given)
    {
        if (isWholeId(one))
        {
            out.push_back(one);
            continue;
        }

        const std::vector<std::string> found = idsOf((*answer)["machines"], one);

        if (found.size() != 1)
        {
            *error = found.empty() ? "no machine is \"" + one + "\" (updraftctl fleet machines lists them)"
                                   : "\"" + one + "\" could be " + std::to_string(found.size()) +
                                         " machines: " + Text::join(found, ", ");

            return std::nullopt;
        }

        if (found[0] != one)
        {
            std::cerr << one << " is " << found[0] << "\n";
        }

        out.push_back(found[0]);
    }

    return out;
}

bool FleetApi::completeIds(CommandLine* p, const std::vector<std::string>& options, std::string* error)
{
    const std::string server = p->value("server");
    for (const std::string& name : options)
    {
        if (!p->isSet(name))
        {
            continue;
        }

        const auto ids = machineIds(server, tokenFor(server), p->values(name), error);

        if (!ids)
        {
            return false;
        }

        p->set(name, *ids);
    }

    return true;
}
