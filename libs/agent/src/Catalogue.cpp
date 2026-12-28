#include "updraft/agent/Catalogue.h"

namespace updraft::agent
{

namespace
{

constexpr const char* kFile = "catalog.file";
constexpr const char* kAccepted = "catalog.accepted";
constexpr const char* kEtag = "catalog.etag";
constexpr const char* kNumbers = "catalog.grants";
constexpr std::chrono::minutes kJudgeAgain{ 30 }; // a certificate may have ended meanwhile
constexpr std::chrono::minutes kTryAgain
{
    1
}; // when it could not be saved: not at each question, which would check all signatures again

}

Catalogue::Catalogue(StateDb& db, const TrustKeeper& trust, TrustKeeper::Log log)
    : m_db(db),
      m_trust(trust),
      m_log(std::move(log)),
      m_keeper(
          trust.trust(),
          [this]
          {
              return m_trust.machineHash();
          },
          { m_serials, m_numbers },
          [this](std::string* why)
          {
              return save(why);
          })
{}

bool Catalogue::save(std::string* why)
{
    if (m_db.setSetting(kAccepted, m_serials.toJson()) && m_db.setSetting(kNumbers, m_numbers.toJson()))
    {
        return true;
    }

    *why = m_db.lastError();

    return false;
}

bool Catalogue::load(std::string* err)
{
    // an unreadable record is as bad as a damaged one: starting empty would let an old catalogue or a withdrawn grant
    // back in
    if (!m_serials.restore(m_db.readSetting(kAccepted).value_or("unreadable")))
    {
        *err = "the record of accepted catalogues is damaged";

        return false;
    }

    if (!m_numbers.restore(m_db.readSetting(kNumbers).value_or("unreadable")))
    {
        *err = "the record of software grants is damaged";

        return false;
    }

    const std::string text = m_db.setting(kFile);
    if (!text.empty() && !m_keeper.restore(text))
    {
        m_log("warn", "the stored software catalogue is not the one accepted last: it is fetched again");
    }

    return true;
}

std::string Catalogue::etag() const
{
    return current() ? m_db.setting(kEtag) : std::string();
}

std::string Catalogue::take(const std::string& json, const std::string& sigFile, const std::string& etag,
                            base::TimePoint now)
{
    std::string signer;

    if (const std::string why = m_keeper.take(json, sigFile, now, &signer); !why.empty())
    {
        return why;
    }

    m_judgedAt.reset();

    const bool changed = m_db.setting(kFile) != json;

    // it is used all the same: what it withdraws counts at once, and without its etag it comes again
    if (changed && !m_db.setSetting(kFile, json))
    {
        return "cannot store the software catalogue: " + m_db.lastError();
    }

    m_db.setSetting(kEtag, etag);

    if (changed)
    {
        m_log("info", "software catalogue " + std::to_string(serial()) + " accepted, approved by " + signer + ": " +
                          std::to_string(current()->packages.size()) + " packages");
    }

    return {};
}

std::int64_t Catalogue::serial() const
{
    const Catalog* catalog = current();

    return catalog ? catalog->serial : -1;
}

std::set<std::string> Catalogue::icons() const
{
    const Catalog* catalog = current();

    if (!catalog)
    {
        return {};
    }

    std::set<std::string> all;

    for (const Catalog::Package& package : catalog->packages)
    {
        if (!package.icon.empty())
        {
            all.insert(package.icon);
        }
    }

    return all;
}

const CatalogKeeper& Catalogue::judged(base::TimePoint now) const
{
    const std::int64_t trust = m_trust.trust().serial();

    if (m_judgedAt && now >= *m_judgedAt && now - *m_judgedAt < m_judgeAgain && trust == m_judgedTrust)
    {
        return m_keeper;
    }

    const std::string why = m_keeper.judge(now);

    if (!why.empty())
    {
        m_log("error", "software grants could not be saved, so none is used: " + why);
    }

    m_judgeAgain = why.empty() ? kJudgeAgain : kTryAgain;
    m_judgedTrust = trust;
    m_judgedAt = now;
    return m_keeper;
}

} // namespace updraft::agent
