#include "updraft/agent/TrustKeeper.h"

#include "updraft/agent_config/AgentConfig.h"

#include "updraft/base/Crypto.h"
#include "updraft/base/Sha256.h"
#include "updraft/certs/Certificate.h"
#include "updraft/fleet/Rights.h"
#include "updraft/model/KeyFingerprint.h"
#include "updraft/model/MachineKey.h"

namespace updraft::agent
{

using base::Crypto;
using base::Json;

namespace
{

constexpr const char* kFile = "trust.file";
constexpr const char* kSeen = "trust.seen";
constexpr const char* kEtag = "trust.etag";

}

Trust TrustKeeper::rooted(const AgentConfig& c)
{
    const auto root = certs::Certificate::parse(c.rootCertificate, nullptr);

    return root ? certs::Certificate::trustIn(*root) : Trust();
}

TrustKeeper::TrustKeeper(StateDb& db, const AgentConfig& config, Log log)
    : m_db(db),
      m_config(config),
      m_log(std::move(log)),
      m_trust(rooted(config))
{}

void TrustKeeper::load()
{
    // A record that can't be read is as bad as a damaged one: somebody in it may have been revoked since.
    m_trust.restore(m_db.readSetting(kFile).value_or("unreadable"));

    for (const char* key : { kSeen, kEtag })
    {
        m_db.setSetting(key,
                        {}); // looked at once more: what was refused is still to be reported, or is understood by now
    }

    if (m_trust.problem().empty())
    {
        return;
    }

    m_problem = "damaged";
    m_log("error", m_trust.problem() + ": nothing new is accepted until this machine is installed again");
}

std::string TrustKeeper::machineHash() const
{
    return MachineKey::idFor(m_trust.home(), m_config.machineId);
}

std::string TrustKeeper::etag() const
{
    return m_db.setting(kEtag);
}

void TrustKeeper::setEtag(const std::string& etag)
{
    m_db.setSetting(kEtag, etag);
}

std::string TrustKeeper::seen() const
{
    return m_db.setting(kSeen);
}

Json TrustKeeper::trustFor(const fleet::ApprovedBy& by) const
{
    if (!m_trust.file())
    {
        return Json();
    }

    TrustFile some;
    some.serial = m_trust.file()->serial;
    some.issued = m_trust.file()->issued;
    some.twoPersonActions = m_trust.file()->twoPersonActions;

    for (const fleet::Approver& s : by.approvers)
    {
        const Account* account = m_trust.file()->find(s.account);

        if (!account)
        {
            continue;
        }

        some.accounts.push_back(*account);

        if (!account->allMachines)
        {
            some.accounts.back().machines = { machineHash() }; // the verifier let it in, so it covers this one
        }
    }

    return Json::parse(some.dump()).value_or(Json());
}

bool TrustKeeper::take(const std::string& json, const std::string& sigFile, const std::string& roots)
{
    const std::string hash = Trust::seenAs(json, sigFile, roots);

    if (hash == seen())
    {
        return true;
    }

    Trust next = m_trust;
    std::string why;
    const auto result = next.take(json, sigFile, &why, roots);

    if (result == Trust::Taken::Changed)
    {
        if (!m_db.setSetting(kFile, next.toJson()))
        {
            m_log("error", "the new trust file could not be saved, so it is not used: " + m_db.lastError());
            return false;
        }

        const bool moved = next.root() != m_trust.root();

        m_trust = std::move(next);

        if (moved)
        {
            m_log("info", "the fleet has a new root: " + KeyFingerprint::of(m_trust.root()));
        }

        m_log("info", "trust file " + std::to_string(m_trust.serial()) +
                          " accepted: " + std::to_string(m_trust.file()->accounts.size()) + " accounts");
    }

    if (result == Trust::Taken::Refused)
    {
        m_log("error", "a trust file is ignored: " + why);
    }

    if (m_trust.problem().empty())
    {
        m_problem = result == Trust::Taken::Refused ? "refused" : "";
    }

    m_db.setSetting(kSeen, hash);
    return true;
}

Json TrustKeeper::report() const
{
    Json json = Json().set("root", KeyFingerprint::of(m_trust.root())).set("serial", m_trust.serial());

    return m_problem.empty() ? json : json.set("problem", m_problem);
}

} // namespace updraft::agent
