#include "updraft/discover/FleetPapers.h"

#include "updraft/base/Crypto.h"
#include "updraft/model/MachineKey.h"

#include <algorithm>
#include <utility>

namespace updraft::discover
{

using base::Crypto;
using base::Json;

Json FleetPapers::toJson() const
{
    Json all = Json::Array{};

    for (const std::string& root : roots)
    {
        all.push(Crypto::toBase64(root));
    }

    Json json = Json()
                    .set("roots", std::move(all))
                    .set("check", check)
                    .set("trust", Json().set("file", trust).set("signature", signature).set("roots", chain));

    return account.empty() ? json : json.set("server", Json().set("account", account).set("check", serverCheck));
}

std::optional<FleetPapers> FleetPapers::read(const Json& json)
{
    const Json& all = json["roots"];
    const Json& file = json["trust"];

    if (!all.isArray() || all.size() == 0 || all.size() > kMaxRoots || !file["file"].isString() ||
        !file["signature"].isString())
    {
        return std::nullopt;
    }

    FleetPapers papers;

    for (const Json& one : all.array())
    {
        auto root = Crypto::fromBase64Up(one.asString(), kMaxRoot);

        if (!root || root->empty())
        {
            return std::nullopt;
        }

        papers.roots.push_back(std::move(*root));
    }

    papers.check = json["check"].asString();
    papers.trust = file["file"].asString();
    papers.signature = file["signature"].asString();
    papers.chain = file["roots"].asString();
    papers.account = json["server"]["account"].asString();
    papers.serverCheck = json["server"]["check"].asString();
    return papers;
}

std::string FleetPapers::rootFor(const EnrollCode& code) const
{
    const auto isMeant = [this, &code](const std::string& root)
    {
        return code.vouchesFor(root, check);
    };

    const auto it = std::ranges::find_if(roots, isMeant);

    return it == roots.end() ? std::string() : *it;
}

std::optional<FleetPapers::Proven> FleetPapers::prove(const EnrollCode& code, const Answer& answer,
                                                      const std::string& machineId, base::TimePoint now,
                                                      std::string* why) const
{
    const auto fail = [why](const std::string& reason)
    {
        *why = reason;

        return std::nullopt;
    };

    if (check.empty())
    {
        return fail("this code was made by an older version, or where the fleet's root isn't known: it needs the "
                    "server's address and the fleet's root certificate as well");
    }

    const std::string root = rootFor(code);
    const std::string key = root.empty() ? std::string() : Trust::rootKeyIn(root);

    if (key.empty())
    {
        return fail("that server gives another fleet's root certificate than the code is for");
    }

    Trust found(key);

    if (found.take(trust, signature, why, chain) != Trust::Taken::Changed)
    {
        return fail("the fleet's trust file is no good: " + *why);
    }

    if (const VouchedServer server{ account, answer.key() }; code.vouchesFor(server, serverCheck))
    {
        found.vouchFor(server);
    }

    *why = answer.problem(found, MachineKey::idFor(found.home(), machineId), now);

    return why->empty() ? std::optional(Proven
    {
        root,
        std::move(found)
    }) : std::nullopt;
}

} // namespace updraft::discover
