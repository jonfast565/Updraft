#include "updraft/model/AccountReport.h"

#include "updraft/base/Text.h"
#include "updraft/base/Time.h"
#include "updraft/model/ComputerDetails.h"

#include <algorithm>

namespace updraft
{

using base::Json;
using Is = AccountReport::Is;
using Fixed = AccountReport::Fixed;

namespace
{

std::optional<Is> isFrom(const Json& j)
{
    for (const Is i : { Is::Yes, Is::No, Is::Unknown })
    {
        if (j.isString() && AccountReport::isName(i) == j.asString())
        {
            return i;
        }
    }

    return std::nullopt;
}

bool validReason(const std::string& s)
{
    return s.size() <= 40 && std::all_of(s.begin(), s.end(),
                                         [](char c)
                                         {
                                             return (c >= 'a' && c <= 'z') || c == '-';
                                         });
}

bool readAccount(const Json& j, AccountReport::Account* a)
{
    const auto enabled = isFrom(j["enabled"]), admin = isFrom(j["admin"]);
    const Json &last = j["last"], &fixed = j["fixed"];

    if (!enabled || !admin || !j["name"].isString() || !AccountReport::validName(j["name"].asString()))
    {
        return false;
    }

    if (!last.isNull() && (!last.isString() || (last.asString() != "never" && !base::Time::parseIso(last.asString()))))
    {
        return false;
    }

    if (!fixed.isNull() && fixed.asString() != "system" && fixed.asString() != "own")
    {
        return false;
    }

    *a =
    {
        j["name"].asString(), *enabled, *admin, last.asString(),
        fixed.isNull()              ? Fixed::No
        : fixed.asString() == "own" ? Fixed::Own
                                    : Fixed::System
    };

    return true;
}

} // namespace

std::string AccountReport::isName(Is i)
{
    return i == Is::Yes ? "yes" : i == Is::No ? "no" : "unknown";
}

bool AccountReport::validName(std::string_view name)
{
    if (name.empty() || name.front() == '-' || name.front() == ' ' || name.back() == ' ' || name == "." || name == "..")
    {
        return false;
    }

    if (name.find_first_of("/\\:;|=,+*?<>\"'[]@%#") != std::string_view::npos)
    {
        return false;
    }

    return base::Text::utf16Length(name) <= kMaxName && ComputerDetails::tidy(name) == name;
}

void AccountReport::add(Account a)
{
    if (accounts.size() >= kMost || !validName(a.name) || find(a.name))
    {
        whole = false;
        return;
    }

    const auto at = std::lower_bound(accounts.begin(), accounts.end(), a,
                                     [](const Account& x, const Account& y)
                                     {
                                         return x.name < y.name;
                                     });
    accounts.insert(at, std::move(a));
}

const AccountReport::Account* AccountReport::find(std::string_view name) const
{
    const auto it = std::find_if(accounts.begin(), accounts.end(),
                                 [name](const Account& a)
                                 {
                                     return a.name == name;
                                 });
    return it == accounts.end() ? nullptr : &*it;
}

Json AccountReport::toJson() const
{
    Json list = Json::Array{};

    for (const Account& a : accounts)
    {
        Json o = Json().set("name", a.name).set("enabled", isName(a.enabled)).set("admin", isName(a.admin));

        if (!a.last.empty())
        {
            o.set("last", a.last);
        }

        if (a.fixed != Fixed::No)
        {
            o.set("fixed", a.fixed == Fixed::Own ? "own" : "system");
        }

        list.push(std::move(o));
    }

    Json out = Json().set("accounts", std::move(list));

    if (!whole)
    {
        out.set("more", true);
    }

    if (!reason.empty())
    {
        out.set("reason", reason);
    }

    return out;
}

std::optional<AccountReport> AccountReport::read(const Json& j)
{
    const Json &more = j["more"], &reason = j["reason"];

    if (!j.isObject() || !j["accounts"].isArray() || j["accounts"].size() > kMost || (!more.isNull() && !more.isBool()))
    {
        return std::nullopt;
    }

    if (!reason.isNull() && (!reason.isString() || !validReason(reason.asString())))
    {
        return std::nullopt;
    }

    AccountReport r;

    for (const Json& one : j["accounts"].array())
    {
        Account a;

        if (!readAccount(one, &a) || r.find(a.name))
        {
            return std::nullopt;
        }

        r.add(std::move(a));
    }

    r.whole = !more.asBool(false);
    r.reason = reason.asString();
    return r;
}

std::map<std::string, Json> AccountReport::facts() const
{
    int admins = 0, enabled = 0;
    bool sureAdmins = whole && reason.empty(), sureEnabled = sureAdmins;

    for (const Account& a : accounts)
    {
        if (a.fixed == Fixed::System || a.enabled == Is::No)
        {
            continue; // nobody signs in with it
        }

        const bool counts = a.enabled == Is::Yes;
        sureEnabled = sureEnabled && counts;
        enabled += counts;

        if (a.admin == Is::No)
        {
            continue;
        }

        sureAdmins = sureAdmins && counts && a.admin == Is::Yes;
        admins += counts && a.admin == Is::Yes;
    }

    return
    {
        { "accounts.admins", sureAdmins ? Json(admins) : Json("unknown") },
        { "accounts.enabled", sureEnabled ? Json(enabled) : Json("unknown") }
    };
}

} // namespace updraft
