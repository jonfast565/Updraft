#include "updraft/fleet/AccountChange.h"

#include <algorithm>

namespace updraft::fleet
{

using base::Json;
using Op = AccountChange::Op;

std::string AccountChange::opName(Op op)
{
    switch (op)
    {
    case Op::Lock:
        return "lock";
    case Op::Unlock:
        return "unlock";
    case Op::Admin:
        return "admin";
    case Op::NoAdmin:
        return "no-admin";
    }

    return {};
}

std::optional<Op> AccountChange::opFrom(std::string_view name)
{
    for (const Op op : { Op::Lock, Op::Unlock, Op::Admin, Op::NoAdmin })
    {
        if (opName(op) == name)
        {
            return op;
        }
    }

    return std::nullopt;
}

std::string AccountChange::nameProblem(std::string_view name)
{
    if (name.empty())
    {
        return "Name the account";
    }

    return AccountReport::validName(name) ? std::string() : "That is not the name of a local account";
}

std::string AccountChange::howLong(int minutes)
{
    const auto of = [](int n, const char* unit)
    {
        return std::to_string(n) + ' ' + unit + (n == 1 ? "" : "s");
    };

    if (minutes % (24 * 60) == 0)
    {
        return of(minutes / (24 * 60), "day");
    }

    return minutes % 60 == 0 ? of(minutes / 60, "hour") : of(minutes, "minute");
}

std::string AccountChange::describe() const
{
    switch (op)
    {
    case Op::Lock:
        return "Lock " + name;
    case Op::Unlock:
        return "Unlock " + name;
    case Op::Admin:
        return "Make " + name + " an administrator " +
               (minutes ? *minutes == 0 ? "for good" : "for " + howLong(*minutes) : "(for how long is missing)");
    case Op::NoAdmin:
        return "Take administrator rights from " + name;
    }

    return {};
}

bool AccountChange::done(const AccountReport& now) const
{
    using Is = AccountReport::Is;
    const AccountReport::Account* account = now.find(name);

    if (!account)
    {
        return false;
    }

    if (op == Op::Lock || op == Op::Unlock)
    {
        return account->enabled == (op == Op::Unlock ? Is::Yes : Is::No);
    }

    return account->admin == (op == Op::Admin ? Is::Yes : Is::No);
}

std::string AccountChange::refusal(const AccountReport& now) const
{
    using Is = AccountReport::Is;
    using Fixed = AccountReport::Fixed;

    if (!now.reason.empty())
    {
        return now.reason;
    }

    const AccountReport::Account* account = now.find(name);

    if (!account)
    {
        return "no-account";
    }

    if (account->fixed != Fixed::No)
    {
        return account->fixed == Fixed::Own ? "own-account" : "system-account";
    }

    if (op == Op::Unlock || op == Op::Admin)
    {
        return {};
    }

    if (op == Op::NoAdmin && account->admin == Is::Unknown)
    {
        return "admin-unknown";
    }

    if (account->enabled == Is::No || account->admin == Is::No)
    {
        return {}; // nobody administers this computer with it
    }

    auto matches = [account](const auto& o)
    {
        return &o != account && o.enabled == Is::Yes && o.admin == Is::Yes;
    };

    const bool another = std::any_of(now.accounts.begin(), now.accounts.end(), std::move(matches));

    return another ? std::string() : "last-admin";
}

bool AccountChange::read(const Json& o, AccountChange* out, std::string* why)
{
    const auto refuse = [why](std::string text)
    {
        if (why)
        {
            *why = std::move(text);
        }

        return false;
    };

    if (!o.isObject())
    {
        return refuse("local_account must be an object");
    }

    for (const auto& [key, v] : o.object())
    {
        if (key != "do" && key != "name" && key != "minutes")
        {
            return refuse("local_account: unknown field " + key);
        }
    }

    const auto op = o["do"].isString() ? opFrom(o["do"].asString()) : std::nullopt;

    if (!op)
    {
        return refuse("local_account.do must be lock, unlock, admin or no-admin");
    }

    if (!o["name"].isString())
    {
        return refuse("local_account needs a name");
    }

    if (std::string bad = nameProblem(o["name"].asString()); !bad.empty())
    {
        return refuse(std::move(bad));
    }

    const Json& minutes = o["minutes"];

    if (*op != Op::Admin && !minutes.isNull())
    {
        return refuse("local_account.minutes belongs to admin");
    }

    if (*op == Op::Admin && (!minutes.isNumber() || minutes.asNumber() != double(minutes.asInt()) ||
                             (minutes.asInt() != 0 && !validMinutes(minutes.asInt()))))
    {
        return refuse("local_account.minutes must be 0 (for good) or 15 and more, at most ten years");
    }

    *out = { *op, o["name"].asString(), std::nullopt };
    if (*op == Op::Admin)
    {
        out->minutes = int(minutes.asInt());
    }

    return true;
}

Json AccountChange::toJson(const AccountChange& c)
{
    Json json = Json().set("do", opName(c.op)).set("name", c.name);

    if (c.minutes)
    {
        json.set("minutes", *c.minutes);
    }

    return json;
}

} // namespace updraft::fleet
