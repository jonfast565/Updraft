#include "updraft/fleet/AuditQuery.h"

#include "AuditFields.h"
#include "updraft/base/Text.h"

#include <algorithm>

namespace updraft::fleet
{

using base::Text;

// Digits only, so "+5", " 5" and "5x" are refused rather than read as 5.
std::optional<std::int64_t> AuditQuery::digits(std::string_view s)
{
    std::int64_t n = 0;

    const auto matches = [](char c)
    {
        return c >= '0' && c <= '9';
    };

    if (s.empty() || s.size() > 16 || !std::all_of(s.begin(), s.end(), matches) || !Text::toInt64(s, &n))
    {
        return std::nullopt;
    }

    return n <= AuditFields::kMaxId ? std::optional(n) : std::nullopt;
}

std::optional<AuditQuery> AuditQuery::parse(std::string_view after, std::string_view limit, std::string* why)
{
    AuditQuery q;

    if (!after.empty() && !(q.after = digits(after)))
    {
        return AuditFields::refuse<AuditQuery>(why, "after must be an entry's number");
    }

    if (limit.empty())
    {
        return q;
    }

    const auto n = digits(limit);

    if (!n || *n < 1 || *n > kMaxLimit)
    {
        return AuditFields::refuse<AuditQuery>(why, "limit must be 1 to 500");
    }

    q.limit = *n;
    return q;
}

} // namespace updraft::fleet
