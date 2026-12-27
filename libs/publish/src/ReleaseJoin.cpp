#include "updraft/publish/ReleaseJoin.h"

#include "updraft/model/DocumentKind.h"
#include "updraft/model/Manifest.h"
#include "updraft/model/Signatures.h"

#include <map>

namespace updraft::publish
{

using base::Json;
using Kind = base::Error::Kind;

std::string ReleaseJoin::named(const Json& m)
{
    return m["product"].asString() + " " + m["version"].asString();
}

std::map<std::string, std::string> ReleaseJoin::systems(const Json& m)
{
    std::map<std::string, std::string> out;

    for (const Json& a : m["artifacts"].array())
    {
        out[a["platform"].asString()] = a.dump();
    }

    return out;
}

base::Result<BuiltManifest> ReleaseJoin::add(const std::string& there, const std::string& signature,
                                             BuiltManifest built, std::string_view secretKey)
{
    const auto refused = [](const std::string& why)
    {
        return base::Error
        {
            Kind::Parse,
            why
        };
    };

    auto old = Json::parse(there);
    const auto next = Json::parse(built.json);

    if (!old || !next || !Manifest::fromJson(there))
    {
        return refused("what is there cannot be read");
    }

    if (named(*old) != named(*next))
    {
        return refused(named(*old) + " is there under this name, not " + named(*next));
    }

    // the very key: nobody signs over what somebody else made
    if (signature != Signatures::file(DocumentKind::Release, there, secretKey))
    {
        return refused(named(*old) + " is there already, approved with another key");
    }

    const auto had = systems(*old);
    Json::Array all = (*old)["artifacts"].array();

    for (const Json& a : (*next)["artifacts"].array())
    {
        const auto same = had.find(a["platform"].asString());
        if (same == had.end())
        {
            all.push_back(a);
        }
        else if (same->second != a.dump())
        {
            return refused(named(*old) + " for " + same->first + " is there already. Give it a new version.");
        }
    }

    if (all.size() == had.size())
    {
        built.json = there;
        built.signature = signature;
        return built;
    }

    old->set("artifacts", std::move(all));

    if (!(*next)["notes_md"].asString().empty())
    {
        old->set("notes_md", (*next)["notes_md"].asString());
    }

    built.json = old->dump(4) + "\n";

    std::string why;
    if (!Manifest::fromJson(built.json, &why))
    {
        return refused("the manifest would be refused by agents: " + why);
    }

    built.signature = Signatures::file(DocumentKind::Release, built.json, secretKey);
    return built;
}

std::string ReleaseJoin::problem(const std::string& there, const std::string& next)
{
    const auto old = Json::parse(there);
    const auto now = Json::parse(next);

    if (!old || !now)
    {
        return "what is there cannot be read";
    }

    if (named(*old) != named(*now))
    {
        return "another version is there under this name";
    }

    const auto has = systems(*now);
    for (const auto& [platform, artifact] : systems(*old))
    {
        if (const auto it = has.find(platform); it == has.end() || it->second != artifact)
        {
            return named(*old) + " for " + platform + " is there already. Give it a new version.";
        }
    }

    return {};
}

} // namespace updraft::publish
