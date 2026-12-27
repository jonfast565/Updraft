#include "updraft/fleet/AuditPage.h"

#include "AuditFields.h"
#include "updraft/fleet/AuditEntry.h"
#include "updraft/fleet/AuditQuery.h"

#include <algorithm>

namespace updraft::fleet
{

using base::Json;

Json AuditPage::toJson() const
{
    Json list = Json::Array{};

    for (const AuditEntry& e : entries)
    {
        list.push(e.toJson());
    }

    Json o;
    o.set("entries", std::move(list))
        .set("next", next)
        .set("first", first)
        .set("more", more)
        .set("source", "server")
        .set("verified", false);
    return keptDays > 0 ? o.set("kept_days", keptDays) : o;
}

std::optional<AuditPage> AuditPage::fromJson(const Json& j, std::string* why)
{
    AuditPage p;

    if (!j["entries"].isArray() || j["entries"].size() > std::size_t(AuditQuery::kMaxLimit))
    {
        return AuditFields::refuse<AuditPage>(why, "expected a list of at most 500 entries");
    }

    for (const Json& v : j["entries"].array())
    {
        auto e = AuditEntry::fromJson(v, why);

        if (!e)
        {
            return std::nullopt;
        }

        if (!p.entries.empty() && e->id <= p.entries.back().id)
        {
            return AuditFields::refuse<AuditPage>(why, "entries must be in order");
        }

        p.entries.push_back(std::move(*e));
    }

    const auto next = j["next"].integer();
    const auto first = j["first"].integer();

    if (!next || !first || *next < 0 || *first < 0 || *next > AuditFields::kMaxId)
    {
        return AuditFields::refuse<AuditPage>(why, "next and first must be entry numbers");
    }

    if (!p.entries.empty() && *next < p.entries.back().id)
    {
        return AuditFields::refuse<AuditPage>(why, "next must not go back");
    }

    p.next = *next;
    p.first = *first;
    p.more = j["more"].asBool();

    if (p.more && p.entries.empty())
    {
        return AuditFields::refuse<AuditPage>(why, "more must come with entries");
    }

    p.keptDays = int(std::clamp<std::int64_t>(j["kept_days"].asInt(), 0, 36500));
    return p;
}

} // namespace updraft::fleet
