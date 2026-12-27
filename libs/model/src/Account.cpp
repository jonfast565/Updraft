#include "updraft/model/Account.h"

#include "TrustFileReader.h"
#include "updraft/model/AccountCertificate.h"

#include <algorithm>

namespace updraft
{

std::string Account::kindName(Kind k)
{
    switch (k)
    {
    case Kind::Service:
        return "service";
    case Kind::Person:
        return "person";
    case Kind::Automation:
        break;
    }

    return "automation";
}

std::optional<Account::Kind> Account::kindFrom(std::string_view name)
{
    for (const Kind k : { Kind::Service, Kind::Person, Kind::Automation })
    {
        if (kindName(k) == name)
        {
            return k;
        }
    }

    return std::nullopt;
}

bool Account::validId(std::string_view id)
{
    if (id.empty() || id.size() > kMaxId || !(TrustFileReader::isLower(id[0]) || TrustFileReader::isDigit(id[0])))
    {
        return false;
    }

    const auto matches = [](char c)
    {
        return TrustFileReader::isLower(c) || TrustFileReader::isDigit(c) || c == '-' || c == '_' || c == '.';
    };

    return std::all_of(id.begin(), id.end(), matches);
}

bool Account::allows(std::string_view right) const
{
    return TrustFileReader::has(may, right);
}

bool Account::covers(std::string_view machineId) const
{
    return allMachines || TrustFileReader::has(machines, machineId);
}

bool Account::runsCode() const
{
    const auto matches = [](const std::string& r)
    {
        return r.starts_with("command:");
    };

    return std::any_of(may.begin(), may.end(), matches);
}

bool Account::isShort() const
{
    return runsCode() && !certificates.empty() &&
           certificates.back().until - certificates.back().from <= kShort + std::chrono::hours(24);
}

base::TimePoint Account::until() const
{
    base::TimePoint last{};

    for (const AccountCertificate& c : certificates)
    {
        last = std::max(last, c.until);
    }

    return last;
}

} // namespace updraft
