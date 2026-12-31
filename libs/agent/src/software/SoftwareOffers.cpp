#include "updraft/agent/SoftwareOffers.h"

#include "ProductList.h"
#include "SoftwareContext.h"
#include "SystemSoftware.h"
#include "updraft/agent/Chosen.h"
#include "updraft/agent_config/ProductConfig.h"
#include "updraft/agent_install/HoldRule.h"
#include "updraft/agent_install/OwnParts.h"
#include "updraft/agent_install/PendingRelease.h"
#include "updraft/agent_install/Removal.h"
#include "updraft/base/Json.h"
#include "updraft/base/Time.h"
#include "updraft/base/Version.h"
#include "updraft/model/Catalog.h"
#include "updraft/model/Grant.h"
#include "updraft/model/PolicyTarget.h"
#include "updraft/model/Resolution.h"
#include "updraft/model/ResolveContext.h"
#include "updraft/model/SoftwareOffer.h"
#include "updraft/rule_lang/Packages.h"

#include <algorithm>
#include <filesystem>

namespace updraft::agent
{

using base::Json;
using base::Version;

SoftwareOffers::Here SoftwareOffers::here() const
{
    Here here
    {
        m_context.policy->stored(),
        m_products.manager()
    };

    if (here.policy && !here.policy->refusal(m_context.config.minPolicySerial, m_context.voice.now()).empty())
    {
        here.policy.reset();
    }

    return here;
}

// The version the policy has for this machine now, "" with the reason when there is none.
std::string SoftwareOffers::target(const Catalog::Package& p, const Grant& g, const Here& h, std::string* version) const
{
    if (!h.policy)
    {
        return "policy";
    }

    ProductConfig pc;
    pc.name = p.id;
    const ResolveContext ctx = m_context.releases->context(pc);

    if (g.kind == Grant::Kind::System)
    {
        if (g.systemName(h.manager).empty())
        {
            return "other-platform";
        }

        *version = h.policy->packageTarget(ctx).version;

        return version->empty() ? "no-version" : "";
    }

    const Resolution res = m_context.releases->resolved(*h.policy, ctx);

    if (res.needsPerson)
    {
        return "goes-back";
    }

    if (!res.target || res.action == Resolution::Action::Blocked)
    {
        return "no-version";
    }

    *version = res.target->toString();

    return PolicyTarget::of(*h.policy, ctx, res).waitsUntil(m_context.voice.now()) ? "not-yet" : "";
}

SoftwareOffers::Offer SoftwareOffers::offer(const std::string& id, const Here& h) const
{
    SoftwareOffer::Facts facts = this->facts(id);
    const Chosen::Entry* mine = m_context.chosen->find(id);
    facts.grant = m_context.catalogue->grant(id, m_context.voice.now());
    Offer currentOffer;
    currentOffer.id = id;
    currentOffer.system =
        facts.grant ? facts.grant->kind == Grant::Kind::System : mine && !mine->product.package.empty();
    currentOffer.installed = facts.installed;

    if (facts.package && facts.grant)
    {
        facts.target = target(*facts.package, *facts.grant, h, &currentOffer.version);
    }

    const auto now = Version::parse(currentOffer.installed);
    const auto next = Version::parse(currentOffer.version);

    facts.newer = !currentOffer.system && now && next && *now < *next && facts.target.empty();

    if (facts.grant && facts.grant->kind == Grant::Kind::System)
    {
        facts.system = m_system.refusal(*facts.grant);
    }
    else if (id == OwnParts::kConsole)
    {
        facts.system = m_products.consoleLacks();
    }

    facts.asked = askedLately(id);
    facts.denied = m_context.settings->denied(id);

    const PendingRelease ready = m_context.releases->pending(id);

    facts.waiting = !ready.empty() && !HoldRule::fetchedAhead(ready.reason());

    const SoftwareOffer offer(std::move(facts));

    currentOffer.install = offer.install();
    currentOffer.remove = offer.remove(true);
    currentOffer.request = offer.request();
    currentOffer.assign = offer.assign();
    currentOffer.state = offer.state();
    return currentOffer;
}

SoftwareOffer::Facts SoftwareOffers::facts(const std::string& id) const
{
    const Chosen::Entry* mine = m_context.chosen->find(id);
    SoftwareOffer::Facts facts;
    facts.portal = m_context.config.portal.enabled;
    facts.working = m_context.installs->has(id) || (m_context.runner() && m_context.runner()->holdsLabel(id));
    facts.managed = m_products.managed(id);
    facts.chosen = mine != nullptr;
    const auto assigned = m_context.settings->assigned();
    const auto it = assigned.find(id);
    const OwnParts::Part* part = OwnParts::find(id);
    facts.required =
        (it != assigned.end() && it->second.required) || (part && part->staysUp); // a whole fleet needs its server
    facts.package = m_context.catalogue->find(id);
    facts.platform = m_context.config.platform;
    facts.groups = m_context.config.audiences();
    facts.installed = m_products.installed(id);
    facts.paused = m_context.host.paused();
    facts.vendors = m_context.config.externalInstallers.enabled;
    facts.requests = m_context.config.report.requests && !m_context.config.report.url.empty();

    if (facts.installed.empty())
    {
        return facts;
    }

    if (!mine || mine->product.package.empty())
    {
        facts.removal = Removal::refusal(m_context.db, id);
    }
    else
    {
        facts.removal =
            m_context.runner()
                ? m_context.runner()->refusal({ fleet::Packages::Op::Remove, { { mine->product.package, {} } } }, true)
                : "packages-off";
    }

    return facts;
}

bool SoftwareOffers::askedLately(const std::string& id) const
{
    const auto asked = Json::parse(m_context.db.setting(kAsked));
    const auto at = asked ? base::Time::parseIso((*asked)[id].asString()) : std::nullopt;

    return at && SoftwareOffer::stands(*at, m_context.voice.now());
}

} // namespace updraft::agent
