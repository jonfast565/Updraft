#include "updraft/model/CatalogKeeper.h"

#include "updraft/model/CheckedGrants.h"

#include "updraft/base/Crypto.h"

#include <utility>

namespace updraft
{

using base::Crypto;

bool CatalogKeeper::restore(std::string_view stored)
{
    m_judged.clear();
    m_hash = Crypto::sha256Hex(stored);
    m_catalog = Catalog::parse(stored, nullptr);

    if (m_catalog &&
        m_records.serials.judge(m_catalog->serial, m_hash, m_trust, m_machine()) != AcceptedSerials::Verdict::Same)
    {
        m_catalog.reset();
    }

    return m_catalog.has_value();
}

std::string CatalogKeeper::take(std::string_view json, std::string_view sigFile, base::TimePoint now,
                                std::string* signer)
{
    const std::string machine = m_machine();
    std::string by;
    std::string why = m_trust.verify(DocumentKind::Catalog, Right::kSoftware, json, sigFile, machine, now, &by);

    if (!why.empty())
    {
        return "The software catalogue is not accepted: " + why;
    }

    const std::string hash = Crypto::sha256Hex(json);
    auto next = m_catalog && hash == m_hash ? m_catalog : Catalog::parse(json, &why);

    if (!next)
    {
        return "The software catalogue is invalid: " + why;
    }

    why = m_records.serials.admit({ "Software catalogue " + std::to_string(next->serial), next->serial, hash, by },
                                  m_trust, machine, m_save);

    if (!why.empty())
    {
        return why;
    }

    if (hash != m_hash)
    {
        m_judged.clear();
    }

    m_catalog = std::move(next);
    m_hash = hash;

    if (signer)
    {
        *signer = by;
    }

    return {};
}

const Catalog* CatalogKeeper::current() const
{
    return m_catalog && m_records.serials.lastCounts(m_trust, m_machine()) ? &*m_catalog : nullptr;
}

const Catalog::Package* CatalogKeeper::find(std::string_view package) const
{
    const Catalog* catalog = current();

    return catalog ? catalog->find(package) : nullptr;
}

std::optional<Grant> CatalogKeeper::checked(const Catalog::Package& p, base::TimePoint now,
                                            const std::set<std::string>& known, CheckedGrants* next,
                                            std::string* why) const
{
    if (!m_records.checked)
    {
        return Catalog::grantOf(p, m_trust, m_machine(), now, why);
    }

    const std::string hash = Crypto::sha256Hex(p.grant + "\n" + p.grantSignatures).substr(0, 32);
    auto grant = known.count(hash) ? Catalog::grantIn(p, why) : Catalog::grantOf(p, m_trust, m_machine(), now, why);

    if (grant)
    {
        next->good.insert(hash);
    }

    return grant;
}

// Also when whoever signed that has gone since, or nobody did: it only ever forbids.
bool CatalogKeeper::saysWithdrawn(const Catalog::Package& p)
{
    const auto grant = Catalog::grantIn(p, nullptr);

    return grant && grant->kind == Grant::Kind::Withdrawn;
}

std::string CatalogKeeper::judge(base::TimePoint now)
{
    m_judged.clear();

    if (!m_catalog)
    {
        return {};
    }

    GrantNumbers numbers = m_records.numbers;
    CheckedGrants next = m_records.checked ? *m_records.checked : CheckedGrants{};

    if (!next.counts(m_trust.serial(), now))
    {
        next =
        {
            m_trust.serial(),
            now,
            {}
        };
    }

    const std::set<std::string> known = std::exchange(next.good, {}); // only what is still in the catalogue is kept
    for (const Catalog::Package& p : m_catalog->packages)
    {
        Judged& judged = m_judged[p.id];
        judged.grant = checked(p, now, known, &next, &judged.why);

        if (!judged.grant)
        {
            judged.withdrawn = saysWithdrawn(p);
        }

        if (judged.grant && !numbers.take(*judged.grant, nullptr))
        {
            judged = { std::nullopt, "its grant is older than one that was seen here", true };
        }

        if (judged.grant && judged.grant->kind == Grant::Kind::Withdrawn)
        {
            judged = { std::nullopt, "it was withdrawn", true };
        }
    }

    std::string why;

    if (keep(std::move(numbers), std::move(next), &why))
    {
        return {};
    }

    for (auto& [id, j] : m_judged)
    {
        j =
        {
            std::nullopt, "its grant could not be remembered: " + why, j.withdrawn
        }; // what can't be must not count either
    }

    return why.empty() ? "the grants could not be saved" : why;
}

bool CatalogKeeper::keep(GrantNumbers numbers, CheckedGrants checked, std::string* why)
{
    if (numbers == m_records.numbers && (!m_records.checked || checked == *m_records.checked))
    {
        return true;
    }

    std::swap(m_records.numbers, numbers);

    if (m_records.checked)
    {
        std::swap(*m_records.checked, checked);
    }

    if (m_save(why))
    {
        return true;
    }

    std::swap(m_records.numbers, numbers);

    if (m_records.checked)
    {
        std::swap(*m_records.checked, checked);
    }

    return false;
}

std::optional<Grant> CatalogKeeper::grant(std::string_view package, base::TimePoint now, std::string* why) const
{
    const auto no = [why](std::string text)
    {
        if (why)
        {
            *why = std::move(text);
        }

        return std::nullopt;
    };

    const Catalog* catalog = current();

    if (!catalog)
    {
        return no("there is no software catalogue here");
    }

    if (catalog->expired(now))
    {
        return no("the software catalogue expired at " + base::Time::toIso(*catalog->expires));
    }

    const auto it = m_judged.find(package);

    if (it == m_judged.end())
    {
        return no("it is not in the software catalogue");
    }

    return it->second.grant ? it->second.grant : no(it->second.why);
}

bool CatalogKeeper::withdrawn(std::string_view package) const
{
    const auto it = m_judged.find(package);

    return it != m_judged.end() && it->second.withdrawn;
}

std::map<std::string, std::string> CatalogKeeper::systemNames(std::string_view manager, base::TimePoint now) const
{
    std::map<std::string, std::string> out;

    const Catalog* catalog = current();
    if (!catalog || catalog->expired(now))
    {
        return out;
    }

    for (const auto& [id, j] : m_judged)
    {
        if (const std::string name = j.grant ? j.grant->systemName(manager) : std::string(); !name.empty())
        {
            out.emplace(name, id);
        }
    }

    return out;
}

} // namespace updraft
