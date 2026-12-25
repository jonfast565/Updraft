#include "updraft/fleet/AccountChange.h"

#include <algorithm>

namespace updraft::fleet {

using base::Json;
using Op = AccountChange::Op;

std::string AccountChange::opName(Op op)
{
    switch (op) {
    case Op::Lock: return "lock";
    case Op::Unlock: return "unlock";
    case Op::Admin: return "admin";
    case Op::NoAdmin: return "no-admin";
    }
    return {};
}

std::optional<Op> AccountChange::opFrom(std::string_view name)
{
    for (const Op op : {Op::Lock, Op::Unlock, Op::Admin, Op::NoAdmin}) if (opName(op) == name) return op;
    return std::nullopt;
}

std::string AccountChange::nameProblem(std::string_view name)
{
    if (name.empty()) return "Name the account";
    return AccountReport::validName(name) ? std::string() : "That is not the name of a local account";
}

std::string AccountChange::describe() const
{
    switch (op) {
    case Op::Lock: return "Lock " + name;
    case Op::Unlock: return "Unlock " + name;
    case Op::Admin: return "Make " + name + " an administrator";
    case Op::NoAdmin: return "Take administrator rights from " + name;
    }
    return {};
}

bool AccountChange::done(const AccountReport &now) const
{
    using Is = AccountReport::Is;
    const AccountReport::Account *a = now.find(name);
    if (!a) return false;
    if (op == Op::Lock || op == Op::Unlock) return a->enabled == (op == Op::Unlock ? Is::Yes : Is::No);
    return a->admin == (op == Op::Admin ? Is::Yes : Is::No);
}

std::string AccountChange::refusal(const AccountReport &now) const
{
    using Is = AccountReport::Is;
    using Fixed = AccountReport::Fixed;
    if (!now.reason.empty()) return now.reason;
    const AccountReport::Account *a = now.find(name);
    if (!a) return "no-account";
    if (a->fixed != Fixed::No) return a->fixed == Fixed::Own ? "own-account" : "system-account";
    if (op == Op::Unlock || op == Op::Admin) return {};
    if (op == Op::NoAdmin && a->admin == Is::Unknown) return "admin-unknown";
    if (a->enabled == Is::No || a->admin == Is::No) return {};   // nobody administers this computer with it
    const bool another = std::any_of(now.accounts.begin(), now.accounts.end(), [a](const auto &o) { return &o != a && o.enabled == Is::Yes && o.admin == Is::Yes; });
    return another ? std::string() : "last-admin";
}

bool AccountChange::read(const Json &o, AccountChange *out, std::string *why)
{
    const auto reject = [why](std::string text) { if (why) *why = std::move(text); return false; };
    if (!o.isObject()) return reject("local_account must be an object");
    for (const auto &[key, v] : o.object()) if (key != "do" && key != "name") return reject("local_account: unknown field " + key);
    const auto op = o["do"].isString() ? opFrom(o["do"].asString()) : std::nullopt;
    if (!op) return reject("local_account.do must be lock, unlock, admin or no-admin");
    if (!o["name"].isString()) return reject("local_account needs a name");
    if (std::string bad = nameProblem(o["name"].asString()); !bad.empty()) return reject(std::move(bad));
    *out = {*op, o["name"].asString()};
    return true;
}

Json AccountChange::toJson(const AccountChange &c) { return Json().set("do", opName(c.op)).set("name", c.name); }

} // namespace updraft::fleet
