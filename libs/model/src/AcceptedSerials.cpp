#include "updraft/model/AcceptedSerials.h"

#include "updraft/base/Json.h"
#include "updraft/model/KeyFingerprint.h"

namespace updraft
{

using base::Json;

bool AcceptedSerials::restore(std::string_view saved)
{
    AcceptedSerials next(m_right);

    if (saved.empty())
    {
        *this = next;

        return true;
    }

    const auto parsed = Json::parse(saved);

    if (!parsed || (*parsed)["format"].integer() != 1 || !(*parsed)["accounts"].isObject())
    {
        return false;
    }

    for (const auto& [account, e] : (*parsed)["accounts"].object())
    {
        const auto serial = e["serial"].integer();

        if (!Account::validId(account) || !serial || *serial < 0 || !KeyFingerprint::valid(e["sha256"].asString()))
        {
            return false;
        }

        next.m_by[account] = { *serial, e["sha256"].asString() };
    }

    next.m_last = (*parsed)["last"].asString();

    if (!next.m_by.contains(next.m_last))
    {
        return false;
    }

    *this = std::move(next);

    return true;
}

std::string AcceptedSerials::toJson() const
{
    if (m_by.empty())
    {
        return {};
    }

    Json accounts
    {
        Json::Object{}
    };

    for (const auto& [account, e] : m_by)
    {
        accounts.set(account, Json().set("serial", e.serial).set("sha256", e.sha256));
    }

    return Json().set("format", 1).set("last", m_last).set("accounts", std::move(accounts)).dump();
}

bool AcceptedSerials::counts(const std::string& account, const Trust& trust, std::string_view machineId) const
{
    const Account* found = trust.file() ? trust.file()->find(account) : nullptr;

    return found && found->allows(m_right) && found->covers(machineId);
}

bool AcceptedSerials::lastCounts(const Trust& trust, std::string_view machineId) const
{
    return counts(m_last, trust, machineId);
}

std::string AcceptedSerials::newestBy() const
{
    if (m_by.empty())
    {
        return {};
    }

    const Entry& last = m_by.at(m_last);
    for (const auto& [account, e] : m_by)
    {
        if (e.serial > last.serial || (e.serial == last.serial && e.sha256 != last.sha256))
        {
            return {};
        }
    }

    return m_last;
}

AcceptedSerials::Verdict AcceptedSerials::judge(std::int64_t serial, std::string_view sha256, const Trust& trust,
                                                std::string_view machineId) const
{
    const Entry* highest = nullptr;

    for (const auto& [account, e] : m_by)
    {
        if (counts(account, trust, machineId) && (!highest || e.serial > highest->serial))
        {
            highest = &e;
        }
    }

    if (!highest || serial > highest->serial)
    {
        return Verdict::Newer;
    }

    if (serial < highest->serial)
    {
        return Verdict::Older;
    }

    return sha256 == highest->sha256 ? Verdict::Same : Verdict::Conflict;
}

void AcceptedSerials::accept(const std::string& account, std::int64_t serial, const std::string& sha256)
{
    m_by[account] = { serial, sha256 };
    m_last = account;
}

std::string AcceptedSerials::admit(const Offered& d, const Trust& trust, std::string_view machineId, const Save& save)
{
    const Verdict verdict = judge(d.serial, d.sha256, trust, machineId);

    if (verdict == Verdict::Older)
    {
        return d.name + " is older than one that was already used here";
    }

    if (verdict == Verdict::Conflict)
    {
        return d.name + " changed without a new number";
    }

    const AcceptedSerials before = *this;

    accept(d.signer, d.serial, d.sha256);

    std::string why;

    if (toJson() == before.toJson() || save(&why))
    {
        return {};
    }

    *this = before;

    return d.name + " could not be remembered, so it is not used: " + why;
}

} // namespace updraft
