#include "InstallLog.h"

#include "Ground.h"
#include "Installed.h"
#include "updraft/legacy/Setup.h"

#include <set>

namespace updraft::legacy
{

std::set<Installed> InstallLog::read(const Ground& ground, const std::string& path, std::string* into)
{
    std::set<Installed> out;
    std::string why;
    const auto text = ground.there(path) ? ground.read(path, &why) : std::nullopt;
    const auto doc = text ? base::Json::parse(*text) : std::nullopt;

    if (doc)
    {
        for (const base::Json& i : (*doc)["items"].array())
        {
            out.insert({ i[0].asString(), i[1].asString(), i[2].asString() });
        }
    }

    if (doc && into)
    {
        *into = (*doc)["folder"].asString();
    }

    return out;
}

std::string InstallLog::text(const Setup::Order& order, const std::string& into, const std::set<Installed>& items)
{
    base::Json::Array all;

    for (const Installed& i : items)
    {
        all.push_back(base::Json(base::Json::Array{ i.kind, i.target, i.meta }));
    }

    return base::Json()
        .set("format", 1)
        .set("product", order.product)
        .set("version", order.version)
        .set("folder", into)
        .set("items", base::Json(std::move(all)))
        .dump();
}

} // namespace updraft::legacy
