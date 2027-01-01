#include "ChosenSoftware.h"

#include "Offer.h"
#include "OwnProduct.h"
#include "updraft/base/Json.h"
#include "updraft/base/Result.h"
#include "updraft/base/Text.h"
#include "updraft/base/Version.h"
#include "updraft/legacy/Attempt.h"
#include "updraft/legacy/Product.h"
#include "updraft/legacy/ProductState.h"
#include "updraft/legacy/Release.h"
#include "updraft/legacy/SoftwareIcons.h"
#include "updraft/legacy/State.h"
#include "updraft/model/AssignedRecord.h"
#include "updraft/model/PolicyTarget.h"
#include "updraft/model/Resolution.h"
#include "updraft/model/ResolveContext.h"
#include "updraft/model/SettingsKeeper.h"
#include "updraft/stuffit/Charset.h"

#include <algorithm>
#include <optional>
#include <utility>

namespace updraft::legacy
{

using base::Json;
using base::Text;
using base::Version;

ChosenSoftware::ChosenSoftware(Common& common, OfferFinder& offerFinder, Installs& installs,
                               SoftwareRemoval& softwareRemoval)
    : m_common(common),
      m_offerFinder(offerFinder),
      m_installs(installs),
      m_softwareRemoval(softwareRemoval)
{}

bool ChosenSoftware::managed(const std::string& id) const
{
    const Product* product = m_common.config.product(id);

    return id == OwnProduct::kId || (product && !product->chosen);
}

void ChosenSoftware::enlist(const std::string& id)
{
    if (m_common.config.product(id) || id == OwnProduct::kId) // this client is kept by OwnProduct, or not at all
    {
        return;
    }

    Product product;
    product.name = id;
    product.automatic = m_common.config.automatic;
    product.chosen = true;

    if (const auto it = m_common.state.products.find(id);
        it != m_common.state.products.end() && !it->second.channel.empty())
    {
        product.channel = it->second.channel;
    }

    m_common.config.products.push_back(std::move(product));
}

bool ChosenSoftware::choose(const std::string& id, bool fleet, std::string* why)
{
    if (id == OwnProduct::kId)
    {
        *why = "Updraft does this by itself";

        return false;
    }

    State next = m_common.state;
    const auto [it, fresh] = next.chosen.try_emplace(id, State::Choice
    {
        fleet,
        m_common.host.now()
    });
    it->second.fleet = it->second.fleet || fleet;

    if (!m_common.save(std::move(next), why))
    {
        return false;
    }

    enlist(id);

    if (m_common.policy)
    {
        m_common.offers[id] = m_offerFinder.offerFor(*m_common.policy, *m_common.config.product(id));
    }

    m_offerFinder.noteOffers();
    return true;
}

// The first install did not work out: it is offered again, not tried again and again. One whose end nobody knows stays.
void ChosenSoftware::dropFailedChoices()
{
    State next = m_common.state;
    std::vector<std::string> gone;

    for (const auto& [id, choice] : m_common.state.chosen)
    {
        const auto it = m_common.state.products.find(id);
        const ProductState state = it == m_common.state.products.end() ? ProductState{} : it->second;
        if (state.installed || state.later || state.last.result == Attempt::Result::Started ||
            state.last.result == Attempt::Result::Opened)
        {
            continue;
        }

        gone.push_back(id);
    }

    for (const std::string& id : gone)
    {
        next.chosen.erase(id);
        next.products.erase(id);
    }

    std::string why;
    if (gone.empty() || !m_common.save(std::move(next), &why))
    {
        return;
    }

    for (const std::string& id : gone)
    {
        m_softwareRemoval.delist(id);
    }
}

AssignedSoftware::Items ChosenSoftware::assigned() const
{
    return SettingsKeeper::parse(m_common.state.settings).assigned(m_common.config.locks);
}

bool ChosenSoftware::held() const
{
    return m_common.state.paused || !m_common.config.window.contains(m_common.host.now());
}

std::string ChosenSoftware::assignedWhy(const std::string& id) const
{
    std::string version;
    const std::string why = SoftwareOffer(offerFacts(id, &version)).assign();
    if (!why.empty())
    {
        return why;
    }

    const auto it = m_common.offers.find(id);
    if (it != m_common.offers.end() && it->second.attended())
    {
        return "attended";
    }

    return held() ? "held" : "";
}

void ChosenSoftware::followAssigned()
{
    const auto items = assigned();
    AssignedRecord record = AssignedRecord::parse(m_common.state.assigned);

    record.keepOnly(items);

    std::string why;

    const auto keep = [&]
    {
        State next = m_common.state;
        next.assigned = record.dump();

        return next.assigned == m_common.state.assigned || m_common.save(std::move(next), &why);
    };

    for (const auto& [id, item] : items)
    {
        const auto known = m_common.state.products.find(id);
        if (known != m_common.state.products.end() && known->second.installed)
        {
            record.here(id, item);
            keepAssigned(id);
            continue;
        }

        if (!record.due(id, item, m_common.host.now()) || !assignedWhy(id).empty())
        {
            continue;
        }

        record.trying(id, item, m_common.host.now());

        if (!keep())
        {
            return; // first: an installer that takes the computer down counts too
        }

        putAssigned(id);
    }

    keep();
}

void ChosenSoftware::keepAssigned(const std::string& id)
{
    const auto it = m_common.state.chosen.find(id);
    std::string why;
    if (!managed(id) && (it == m_common.state.chosen.end() || !it->second.fleet) && m_common.catalogue->grant(id))
    {
        choose(id, true, &why);
    }
}

void ChosenSoftware::putAssigned(const std::string& id)
{
    std::string why;

    if (!choose(id, true, &why))
    {
        return;
    }

    const Offer offer = m_common.offers[id];

    m_common.automatic = true;

    if (offer.kind == Offer::Kind::Ready && !offer.attended())
    {
        m_installs.run(*m_common.config.product(id), offer, &why);
    }

    m_common.automatic = false;
    dropFailedChoices();
}

SoftwareOffer::Facts ChosenSoftware::offerFacts(const std::string& id, std::string* version) const
{
    const auto known = m_common.state.products.find(id);
    const ProductState state = known == m_common.state.products.end() ? ProductState{} : known->second;
    SoftwareOffer::Facts facts;
    facts.portal = m_common.config.portal.enabled;
    facts.managed = managed(id);
    facts.chosen = m_common.state.chosen.count(id) > 0;
    facts.package = m_common.catalogue ? m_common.catalogue->find(id) : nullptr;
    facts.grant = m_common.catalogue ? m_common.catalogue->grant(id) : std::nullopt;
    facts.platform = m_common.host.platform();
    facts.groups = m_common.config.audiences();
    facts.installed = state.installed ? state.installed->toString() : std::string();
    facts.waiting = state.later.has_value();
    facts.paused = m_common.state.paused;
    facts.vendors = m_common.config.external.enabled;
    facts.requests = m_common.config.report.requests && m_common.hasFleet();
    const SettingsKeeper fleet = SettingsKeeper::parse(m_common.state.settings);
    const auto denied = fleet.denied();
    facts.denied = std::find(denied.begin(), denied.end(), id) != denied.end();
    const auto items = fleet.assigned(m_common.config.locks);
    const auto item = items.find(id);
    facts.required = item != items.end() && item->second.required;
    const auto asked = m_common.state.asked.find(id);
    facts.asked = asked != m_common.state.asked.end() && SoftwareOffer::stands(asked->second, m_common.host.now());

    if (state.installed)
    {
        facts.removal = m_softwareRemoval.removalRefusal(id, state);
    }

    if (facts.package && facts.grant)
    {
        facts.target = targetOf(id, *facts.grant, version);
    }

    const auto next = Version::parse(*version);

    facts.newer = facts.target.empty() && state.installed && next && *state.installed < *next;
    return facts;
}

std::string ChosenSoftware::targetOf(const std::string& id, const Grant& grant, std::string* version) const
{
    if (!m_common.policy)
    {
        return "policy";
    }

    if (grant.kind != Grant::Kind::Release)
    {
        return "other-platform";
    }

    Product product;
    product.name = id;

    if (const Product* mine = m_common.config.product(id))
    {
        product = *mine;
    }

    ResolveContext ctx
    {
        product.name,
        product.channel,
        m_common.host.platform(),
        m_common.machineId(),
        m_common.config.hostGroups,
        {},
        m_offerFinder.ownGroups()
    };

    if (const auto it = m_common.state.products.find(id); it != m_common.state.products.end())
    {
        ctx.installed = it->second.installed;
    }

    const Resolution resolution = m_offerFinder.resolved(*m_common.policy, ctx);

    if (resolution.needsPerson)
    {
        return "goes-back";
    }

    if (!resolution.target || resolution.action == Resolution::Action::Blocked)
    {
        return "no-version";
    }

    *version = resolution.target->toString();

    return PolicyTarget::of(*m_common.policy, ctx, resolution).waitsUntil(m_common.host.now()) ? "not-yet" : "";
}

std::vector<SoftwareStatus> ChosenSoftware::software() const
{
    std::vector<SoftwareStatus> out;
    const Catalog* catalog = m_common.catalogue ? m_common.catalogue->current() : nullptr;

    if (catalog)
    {
        addOffered(*catalog, &out);
    }

    for (const auto& [id, choice] : m_common.state.chosen)
    {
        if (!catalog || !catalog->find(id))
        {
            out.push_back(softwareOf(id));
        }
    }

    return out;
}

void ChosenSoftware::addOffered(const Catalog& catalog, std::vector<SoftwareStatus>* out) const
{
    for (const Catalog::Package& package : catalog.packages)
    {
        const auto grant = m_common.catalogue->grant(package.id);
        const bool mine = m_common.state.chosen.count(package.id) > 0;
        if (mine || (package.listed && package.isFor(m_common.config.audiences()) && grant &&
                     grant->kind == Grant::Kind::Release && package.runsOn(m_common.host.platform())))
        {
            out->push_back(softwareOf(package.id));
        }
    }
}

SoftwareStatus ChosenSoftware::softwareOf(const std::string& id) const
{
    SoftwareStatus status;
    status.id = status.name = id;
    const SoftwareOffer::Facts facts = offerFacts(id, &status.version);

    if (const Catalog::Package* package = facts.package)
    {
        describe(&status, *package);
    }

    status.installed = facts.installed;

    const SoftwareOffer offer(facts);

    status.state = offer.state();
    status.install = offer.install();
    status.remove = offer.remove(true);
    status.request = offer.request();
    status.denied = facts.asked && facts.denied;
    return status;
}

void ChosenSoftware::describe(SoftwareStatus* status, const Catalog::Package& package) const
{
    status->name = package.name;
    status->summary = package.summary;
    status->publisher = package.publisher;
    status->icon = package.iconPlain;
    status->tags = package.tags;
    status->top = package.category;

    for (const Catalog::Category& category : m_common.catalogue->current()->categories)
    {
        if (category.id != package.category)
        {
            continue;
        }

        status->category = category.name;

        if (!category.parent.empty())
        {
            status->top = category.parent;
        }
    }
}

void ChosenSoftware::fetchIcons()
{
    if (!m_common.config.portal.enabled)
    {
        return;
    }

    std::vector<std::string> wanted;

    for (const SoftwareStatus& s : software())
    {
        if (!s.icon.empty())
        {
            wanted.push_back(s.icon);
        }
    }

    SoftwareIcons(m_common.host, m_common.config, m_common.folder).fetch(wanted);
}

bool ChosenSoftware::get(const std::string& id, std::string* why)
{
    const SoftwareStatus status = softwareOf(id);
    if (!status.install.empty())
    {
        *why = SoftwareOffer::text(status.install);

        return false;
    }

    if (!choose(id, false, why))
    {
        return false;
    }

    const Offer offer = m_common.offers[id];
    const bool done = offer.kind == Offer::Kind::Ready && m_installs.run(*m_common.config.product(id), offer, why);

    if (!done && why->empty())
    {
        *why = offer.reason.empty() ? "There is no version for this computer yet" : offer.reason;
    }

    dropFailedChoices();
    return done;
}

bool ChosenSoftware::ask(const std::string& id, const std::string& note, std::string* why)
{
    const std::string text = Text::trimmed(Charset::toUtf8(note, m_common.host.charset()));

    const std::string no = softwareOf(id).request;
    const bool plain = SoftwareOffer::validNote(text);
    if (!plain || !no.empty())
    {
        *why = SoftwareOffer::text(plain ? no : "note");

        return false;
    }

    Json json = Json().set("type", "software_request").set("machine", m_common.scopeId()).set("package", id);

    if (!text.empty())
    {
        json.set("note", text);
    }

    State next = m_common.state;
    next.asked[id] = m_common.host.now();

    next.report(json.dump());
    return m_common.save(std::move(next), why);
}

bool ChosenSoftware::remove(const std::string& id, std::string* why)
{
    std::string version;
    const std::string no = SoftwareOffer(offerFacts(id, &version)).remove(true);
    if (!no.empty())
    {
        *why = SoftwareOffer::text(no);

        return false;
    }

    return m_softwareRemoval.takeAway(id, why);
}

Commands::Outcome ChosenSoftware::orderedAway(const fleet::Command& c)
{
    std::string version;
    std::string why;

    const std::string no = SoftwareOffer(offerFacts(c.product, &version)).remove(false);
    if (!no.empty())
    {
        return { "refused", no };
    }

    return m_softwareRemoval.takeAway(c.product, &why) ? Commands::Outcome{ "applied", "" }
                                                       : Commands::Outcome{ "failed", "uninstall" };
}

} // namespace updraft::legacy
