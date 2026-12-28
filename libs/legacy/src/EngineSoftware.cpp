// The software portal's side of the engine: what the catalogue offers this computer, choosing it, removing it and
// asking for it. The agent has the same in libs/agent/src/Software.cpp, and both follow SoftwareOffer.
#include "updraft/legacy/Engine.h"
#include "updraft/legacy/SoftwareStatus.h"

#include "updraft/base/Text.h"
#include "updraft/legacy/Setup.h"
#include "updraft/legacy/SoftwareIcons.h"
#include "updraft/model/AssignedRecord.h"
#include "updraft/model/InstallPermit.h"
#include "updraft/model/PolicyTarget.h"
#include "updraft/model/SettingsKeeper.h"

#include <algorithm>
#include <chrono>

namespace updraft::legacy
{

using base::Json;
using base::Text;
using base::Version;

bool Engine::managed(const std::string& id) const
{
    const Product* product = m_config.product(id);

    return product && !product->chosen;
}

void Engine::enlist(const std::string& id)
{
    if (m_config.product(id))
    {
        return;
    }

    Product product;
    product.name = id;
    product.automatic = m_config.automatic;
    product.chosen = true;

    if (const auto it = m_state.products.find(id); it != m_state.products.end() && !it->second.channel.empty())
    {
        product.channel = it->second.channel;
    }

    m_config.products.push_back(std::move(product));
}

void Engine::delist(const std::string& id)
{
    const auto matches = [&](const Product& p)
    {
        return p.chosen && p.name == id;
    };

    std::erase_if(m_config.products, matches);
    m_offers.erase(id);
}

bool Engine::choose(const std::string& id, bool fleet, std::string* why)
{
    State next = m_state;
    const auto [it, fresh] = next.chosen.try_emplace(id, State::Choice
    {
        fleet,
        m_host.now()
    });
    it->second.fleet = it->second.fleet || fleet;

    if (!save(std::move(next), why))
    {
        return false;
    }

    enlist(id);

    if (m_policy)
    {
        m_offers[id] = offerFor(*m_policy, *m_config.product(id));
    }

    noteOffers();
    return true;
}

// The first install did not work out: it is offered again, not tried again and again. One whose end nobody knows stays.
void Engine::dropFailedChoices()
{
    State next = m_state;
    std::vector<std::string> gone;

    for (const auto& [id, choice] : m_state.chosen)
    {
        const auto it = m_state.products.find(id);
        const ProductState state = it == m_state.products.end() ? ProductState{} : it->second;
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
    if (gone.empty() || !save(std::move(next), &why))
    {
        return;
    }

    for (const std::string& id : gone)
    {
        delist(id);
    }
}

AssignedSoftware::Items Engine::assigned() const
{
    return SettingsKeeper::parse(m_state.settings).assigned(m_config.locks);
}

bool Engine::held() const
{
    return m_state.paused || !m_config.window.contains(m_host.now());
}

std::string Engine::assignedWhy(const std::string& id) const
{
    std::string version;
    const std::string why = SoftwareOffer(offerFacts(id, &version)).assign();
    if (!why.empty())
    {
        return why;
    }

    const auto it = m_offers.find(id);
    if (it != m_offers.end() && it->second.attended())
    {
        return "attended";
    }

    return held() ? "held" : "";
}

void Engine::followAssigned()
{
    const auto items = assigned();
    AssignedRecord record = AssignedRecord::parse(m_state.assigned);

    record.keepOnly(items);

    std::string why;

    const auto keep = [&]
    {
        State next = m_state;
        next.assigned = record.dump();

        return next.assigned == m_state.assigned || save(std::move(next), &why);
    };

    for (const auto& [id, item] : items)
    {
        const auto known = m_state.products.find(id);
        if (known != m_state.products.end() && known->second.installed)
        {
            record.here(id, item);
            keepAssigned(id);
            continue;
        }

        if (!record.due(id, item, m_host.now()) || !assignedWhy(id).empty())
        {
            continue;
        }

        record.trying(id, item, m_host.now());

        if (!keep())
        {
            return; // first: an installer that takes the computer down counts too
        }

        putAssigned(id);
    }

    keep();
}

void Engine::keepAssigned(const std::string& id)
{
    const auto it = m_state.chosen.find(id);
    std::string why;
    if (!managed(id) && (it == m_state.chosen.end() || !it->second.fleet) && m_catalogue->grant(id))
    {
        choose(id, true, &why);
    }
}

void Engine::putAssigned(const std::string& id)
{
    std::string why;

    if (!choose(id, true, &why))
    {
        return;
    }

    const Offer offer = m_offers[id];

    m_automatic = true;

    if (offer.kind == Offer::Kind::Ready && !offer.attended())
    {
        run(*m_config.product(id), offer, &why);
    }

    m_automatic = false;
    dropFailedChoices();
}

// "" = this release may be installed. The settings' own products need a grant only for a vendor's installer.
std::string Engine::grantRefusal(const Artifact& a, const Product& product, bool* settings, For what) const
{
    Address from;
    if (const std::string bad = a.url.empty() ? std::string() : vendorAddress(a, &from); !bad.empty())
    {
        return bad;
    }

    const auto no = InstallPermit::refusal(permitFacts(a, product, what));

    if (no && no->settings)
    {
        *settings = true;
    }

    return no ? no->why : std::string();
}

InstallPermit::Facts Engine::permitFacts(const Artifact& a, const Product& product, For what) const
{
    InstallPermit::Facts facts
    {
        a,
        m_config.external.enabled,
        product.chosen && what != For::Back,
        {},
        {},
        {},
        {}
    };

    if (m_catalogue)
    {
        facts.grant = m_catalogue->grant(product.name, &facts.missing);
    }

    if (const auto it = m_accepted.find(product.name); it != m_accepted.end())
    {
        facts.accepted.insert(it->second);
    }

    facts.optional = m_config.external.withoutGrant && !product.chosen;
    facts.withdrawn = m_catalogue && m_catalogue->withdrawn(product.name);

    Address from;
    if (!a.url.empty() && vendorAddress(a, &from).empty())
    {
        facts.server = from.server();
    }

    return facts;
}

SoftwareOffer::Facts Engine::offerFacts(const std::string& id, std::string* version) const
{
    const auto known = m_state.products.find(id);
    const ProductState state = known == m_state.products.end() ? ProductState{} : known->second;
    SoftwareOffer::Facts facts;
    facts.portal = m_config.portal.enabled;
    facts.managed = managed(id);
    facts.chosen = m_state.chosen.count(id) > 0;
    facts.package = m_catalogue ? m_catalogue->find(id) : nullptr;
    facts.grant = m_catalogue ? m_catalogue->grant(id) : std::nullopt;
    facts.platform = m_host.platform();
    facts.groups = m_config.audiences();
    facts.installed = state.installed ? state.installed->toString() : std::string();
    facts.waiting = state.later.has_value();
    facts.paused = m_state.paused;
    facts.vendors = m_config.external.enabled;
    facts.requests = m_config.report.requests && hasFleet();
    const SettingsKeeper fleet = SettingsKeeper::parse(m_state.settings);
    const auto denied = fleet.denied();
    facts.denied = std::find(denied.begin(), denied.end(), id) != denied.end();
    const auto items = fleet.assigned(m_config.locks);
    const auto item = items.find(id);
    facts.required = item != items.end() && item->second.required;
    const auto asked = m_state.asked.find(id);
    facts.asked = asked != m_state.asked.end() && SoftwareOffer::stands(asked->second, m_host.now());

    if (state.installed)
    {
        facts.removal = removalRefusal(id, state);
    }

    if (facts.package && facts.grant)
    {
        facts.target = targetOf(id, *facts.grant, version);
    }

    const auto next = Version::parse(*version);

    facts.newer = facts.target.empty() && state.installed && next && *state.installed < *next;
    return facts;
}

std::string Engine::targetOf(const std::string& id, const Grant& grant, std::string* version) const
{
    if (!m_policy)
    {
        return "policy";
    }

    if (grant.kind != Grant::Kind::Release)
    {
        return "other-platform";
    }

    Product product;
    product.name = id;

    if (const Product* mine = m_config.product(id))
    {
        product = *mine;
    }

    ResolveContext ctx
    {
        product.name,
        product.channel,
        m_host.platform(),
        machineId(),
        m_config.hostGroups,
        {},
        ownGroups()
    };

    if (const auto it = m_state.products.find(id); it != m_state.products.end())
    {
        ctx.installed = it->second.installed;
    }

    const Resolution resolution = resolved(*m_policy, ctx);

    if (resolution.needsPerson)
    {
        return "goes-back";
    }

    if (!resolution.target || resolution.action == Resolution::Action::Blocked)
    {
        return "no-version";
    }

    *version = resolution.target->toString();

    return PolicyTarget::of(*m_policy, ctx, resolution).waitsUntil(m_host.now()) ? "not-yet" : "";
}

std::vector<SoftwareStatus> Engine::software() const
{
    std::vector<SoftwareStatus> out;
    const Catalog* catalog = m_catalogue ? m_catalogue->current() : nullptr;

    if (catalog)
    {
        addOffered(*catalog, &out);
    }

    for (const auto& [id, choice] : m_state.chosen)
    {
        if (!catalog || !catalog->find(id))
        {
            out.push_back(softwareOf(id));
        }
    }

    return out;
}

void Engine::addOffered(const Catalog& catalog, std::vector<SoftwareStatus>* out) const
{
    for (const Catalog::Package& package : catalog.packages)
    {
        const auto grant = m_catalogue->grant(package.id);
        const bool mine = m_state.chosen.count(package.id) > 0;
        if (mine || (package.listed && package.isFor(m_config.audiences()) && grant &&
                     grant->kind == Grant::Kind::Release && package.runsOn(m_host.platform())))
        {
            out->push_back(softwareOf(package.id));
        }
    }
}

SoftwareStatus Engine::softwareOf(const std::string& id) const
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

void Engine::describe(SoftwareStatus* status, const Catalog::Package& package) const
{
    status->name = package.name;
    status->summary = package.summary;
    status->publisher = package.publisher;
    status->icon = package.iconPlain;
    status->tags = package.tags;
    status->top = package.category;

    for (const Catalog::Category& category : m_catalogue->current()->categories)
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

void Engine::fetchIcons()
{
    if (!m_config.portal.enabled)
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

    SoftwareIcons(m_host, m_config, m_folder).fetch(wanted);
}

bool Engine::get(const std::string& id, std::string* why)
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

    const Offer offer = m_offers[id];
    const bool done = offer.kind == Offer::Kind::Ready && run(*m_config.product(id), offer, why);

    if (!done && why->empty())
    {
        *why = offer.reason.empty() ? "There is no version for this computer yet" : offer.reason;
    }

    dropFailedChoices();
    return done;
}

bool Engine::ask(const std::string& id, const std::string& note, std::string* why)
{
    const std::string text = Text::trimmed(Charset::toUtf8(note, m_host.charset()));

    const std::string no = softwareOf(id).request;
    const bool plain = SoftwareOffer::validNote(text);
    if (!plain || !no.empty())
    {
        *why = SoftwareOffer::text(plain ? no : "note");

        return false;
    }

    Json json = Json().set("type", "software_request").set("machine", scopeId()).set("package", id);

    if (!text.empty())
    {
        json.set("note", text);
    }

    State next = m_state;
    next.asked[id] = m_host.now();

    next.report(json.dump());
    return save(std::move(next), why);
}

// What is known without the network: the package's own record, or what its manifest said when it was installed.
std::string Engine::removalRefusal(const std::string& id, const ProductState& p) const
{
    if (p.installer.empty())
    {
        return Setup(m_host, m_folder).has(id) ? "" : "by-hand";
    }

    const auto spec = installerOf(p);

    return spec && uninstallerRefusal(*spec).empty() ? "" : "by-hand";
}

std::optional<InstallerSpec> Engine::installerOf(const ProductState& p)
{
    const auto parsed = Json::parse(p.installer);

    return parsed ? InstallerSpec::fromJson(*parsed) : std::nullopt;
}

bool Engine::remove(const std::string& id, std::string* why)
{
    std::string version;
    const std::string no = SoftwareOffer(offerFacts(id, &version)).remove(true);
    if (!no.empty())
    {
        *why = SoftwareOffer::text(no);

        return false;
    }

    return takeAway(id, why);
}

Commands::Outcome Engine::orderedAway(const fleet::Command& c)
{
    std::string version;
    std::string why;

    const std::string no = SoftwareOffer(offerFacts(c.product, &version)).remove(false);
    if (!no.empty())
    {
        return { "refused", no };
    }

    return takeAway(c.product, &why) ? Commands::Outcome{ "applied", "" } : Commands::Outcome{ "failed", "uninstall" };
}

bool Engine::takeAway(const std::string& id, std::string* why)
{
    const Product* mine = m_config.product(id);
    Product product;
    product.name = id;

    if (mine)
    {
        product = *mine;
    }

    State next = m_state;
    next.products[id].removing = true;

    if (!save(std::move(next), why))
    {
        return false; // no record, nothing is touched
    }

    const ProductState state = m_state.products[id];

    m_host.working("Removing " + id + " " + state.installed->toString());

    if (!state.installer.empty())
    {
        *why = runUninstaller(*installerOf(state), *state.installed);
    }
    else
    {
        Setup setup(m_host, m_folder);
        bool restart = false;
        *why = setup.remove(
            { id, state.installed->toString(), state.installed->toString(), "uninstall", m_config.applications },
            &restart);
        if (why->empty() && !(*why = setup.keep()).empty())
        {
            setup.putBack();
        }
    }

    std::string unsaved;
    const bool saved =
        why->empty() ? removed(product, &unsaved) : notRemoved(product, "Could not be removed: " + *why, &unsaved);
    if (!saved && why->empty())
    {
        *why = unsaved;
    }

    return why->empty();
}

bool Engine::removed(const Product& product, std::string* why)
{
    State next = m_state;
    const Version gone = next.products[product.name].installed.value_or(Version());

    if (next.products[product.name].installed)
    {
        next.had[product.name] = gone;
    }

    next.products.erase(product.name);
    next.chosen.erase(product.name);
    next.ended(product.name, { Attempt::Result::Removed, gone, m_host.now(), {} });
    tellRemoval(product, gone, true, &next);

    if (!save(std::move(next), why))
    {
        return false;
    }

    delist(product.name);
    return true;
}

bool Engine::notRemoved(const Product& product, const std::string& message, std::string* why)
{
    State next = m_state;
    ProductState& state = next.products[product.name];
    state.removing = false;

    state.last =
    {
        Attempt::Result::Failed, state.installed.value_or(Version()), m_host.now(),
        Charset::toUtf8(message, m_host.charset())
    };

    next.ended(product.name, state.last);
    tellRemoval(product, state.last.version, false, &next);
    return save(std::move(next), why);
}

void Engine::tellRemoval(const Product& product, const Version& version, bool ok, State* next) const
{
    if (!m_membership || !m_config.report.state)
    {
        return;
    }

    Json json = Json()
                    .set("machine", scopeId())
                    .set("platform", platform())
                    .set("agent", Engine::version().toString())
                    .set("product", product.name)
                    .set("from", version.toString());

    json.set("version", version.toString())
        .set("channel", product.channel)
        .set("kind", "uninstall")
        .set("automatic", false);
    json.set("outcome", ok ? "succeeded" : "failed").set("rollback", false).set("ts", base::Time::toIso(m_host.now()));

    if (!ok)
    {
        json.set("error_code", "uninstall");
    }

    next->report(json.dump());
}

// The computer stopped while something was being removed. A package's own record says whether it is gone; a vendor's
// uninstaller leaves none.
void Engine::settleRemoval(const Product& product, const std::string& trouble)
{
    std::string why;
    const bool package = m_state.products[product.name].installer.empty();

    if (package && !Setup(m_host, m_folder).has(product.name))
    {
        removed(product, &why);
        return;
    }

    const std::string end = !package ? "it may be half removed" : trouble.empty() ? "it was put back" : trouble;

    notRemoved(product, "Removing it was interrupted: " + end, &why);
}

Json Engine::softwareReport() const
{
    Json packages = Json::Array{};

    for (const auto& [id, choice] : m_state.chosen)
    {
        const auto it = m_state.products.find(id);
        if (it != m_state.products.end() && it->second.installed)
        {
            packages.push(Json()
                              .set("id", id)
                              .set("kind", "release")
                              .set("version", it->second.installed->toString())
                              .set("by", choice.fleet ? "fleet" : "person"));
        }
    }

    const Catalog* catalog = m_catalogue ? m_catalogue->current() : nullptr;
    Json json = Json()
                    .set("type", "software")
                    .set("machine", scopeId())
                    .set("catalog", catalog ? catalog->serial : std::int64_t(-1))
                    .set("manager", "")
                    .set("packages", std::move(packages));
    const AssignedRecord record = AssignedRecord::parse(m_state.assigned);
    Json missing = Json::Object{};

    for (const auto& [id, item] : assigned())
    {
        const auto it = m_state.products.find(id);
        if (it != m_state.products.end() && it->second.installed)
        {
            continue;
        }

        const std::string why = record.why(id, item);

        missing.set(id, Json()
                            .set("number", item.number)
                            .set("why", why.empty() && m_policy ? assignedWhy(id)
                                                                : why)); // before a check nothing is known yet
    }

    if (missing.size() > 0)
    {
        json.set("missing", std::move(missing));
    }

    return json;
}

} // namespace updraft::legacy
