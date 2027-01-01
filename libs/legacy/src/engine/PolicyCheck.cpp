#include "PolicyCheck.h"

#include "updraft/base/Crypto.h"
#include "updraft/legacy/Download.h"
#include "updraft/legacy/Product.h"
#include "updraft/legacy/Release.h"
#include "updraft/legacy/State.h"
#include "updraft/model/Trust.h"

#include <utility>

namespace updraft::legacy
{

PolicyCheck::PolicyCheck(Common& common, OfferFinder& offerFinder, OwnProduct& ownProduct)
    : m_common(common),
      m_offerFinder(offerFinder),
      m_ownProduct(ownProduct)
{}

bool PolicyCheck::check(std::string* why)
{
    m_common.offers.clear();
    m_common.policy.reset();

    // Read before the trust file and checked after it: whoever replaces both puts the trust file there first.
    const auto file = Release::policy(m_common.host, m_common.config);

    m_common.nothingYet = !file && awaitsFirstPolicy(file.error().message);

    if (!file)
    {
        *why = m_common.nothingYet ? "The fleet has published nothing yet" : file.error().message;

        return false;
    } // a server that is not there is not asked twice

    const std::string trust = followTrust();
    std::string signer;
    std::string bad =
        m_common.trust.verifyPolicy(file->bytes, file->signature, m_common.scopeId(), m_common.host.now(), &signer);

    if (!bad.empty())
    {
        *why = m_common.config.policyPath + ": " + bad + (trust.empty() ? "" : " (" + trust + ")");

        return false;
    }

    auto policy = Policy::fromJson(file->bytes, &bad);

    if (!policy)
    {
        *why = "The policy is invalid: " + bad;

        return false;
    }

    *why = acceptPolicy(*policy, base::Crypto::sha256Hex(file->bytes), signer);
    if (!why->empty())
    {
        return false;
    }

    m_common.policy = std::move(policy);
    m_common.catalogueTrouble = m_common.catalogue->fetch();
    m_ownProduct.refresh();

    for (const Product& p : m_common.config.products)
    {
        m_common.offers[p.name] = m_offerFinder.offerFor(*m_common.policy, p);
    }

    m_offerFinder.noteOffers();
    return true;
}

// The fleet's own server has no policy, and this computer never had one: a new fleet, not a fault. As
// PolicyDesk::awaitsFirstPolicy.
bool PolicyCheck::awaitsFirstPolicy(const std::string& why) const
{
    const auto& fleet = m_common.config.report.server;

    return fleet && m_common.config.updates.web() && m_common.config.updates.server() == fleet->server() &&
           m_common.config.updates.port() == fleet->port() && m_common.state.policies.lastSerial() < 0 &&
           why.find(Download::kMissing) != std::string::npos;
}

std::string PolicyCheck::followTrust()
{
    const auto file = Release::trust(m_common.host, m_common.config);

    if (!file)
    {
        return m_common.trust.file() ? std::string() : file.error().message; // the one known goes on being good
    }

    Trust next = m_common.trust;
    std::string why;
    const std::string roots = m_common.trust.rootSigned(file->bytes, file->signature)
                                  ? std::string()
                                  : Release::roots(m_common.host, m_common.config);
    const auto taken = next.take(file->bytes, file->signature, &why, roots);

    m_common.trustRefused = taken == Trust::Taken::Refused ? why : std::string();

    if (taken == Trust::Taken::Refused)
    {
        return why;
    }

    if (taken == Trust::Taken::Same)
    {
        return {};
    }

    State state = m_common.state;
    state.trust = next.toJson();

    if (!m_common.save(std::move(state), &why))
    {
        return why; // not remembered, not used
    }

    m_common.trust = std::move(next);
    m_common.catalogue->judge(); // whoever let software in may have left
    return {};
}

// Someone who can only put an old, still correctly signed policy in the folder gets no further than this.
std::string PolicyCheck::acceptPolicy(const Policy& policy, const std::string& sha256, const std::string& signer)
{
    const std::string why = policy.refusal(m_common.config.minPolicySerial, m_common.host.now());
    if (!why.empty())
    {
        return why;
    }

    const auto save = [this](std::string* w)
    {
        return m_common.file.save(m_common.state, w);
    };

    return m_common.state.policies.admit({ "Policy " + std::to_string(policy.serial), policy.serial, sha256, signer },
                                         m_common.trust, m_common.scopeId(), save);
}

} // namespace updraft::legacy
