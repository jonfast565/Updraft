// The software portal's side of the engine: what the catalogue offers this computer, choosing it, removing it and asking for it. The agent has the
// same in libs/agent/src/Software.cpp, and both follow SoftwareOffer.
#include "updraft/legacy/Engine.h"

#include "updraft/base/Text.h"
#include "updraft/legacy/Setup.h"
#include "updraft/legacy/SoftwareIcons.h"
#include "updraft/model/InstallPermit.h"
#include "updraft/model/MachineSettings.h"
#include "updraft/model/PolicyTarget.h"

#include <algorithm>
#include <chrono>

namespace updraft::legacy
{

using base::Json;
using base::Text;
using base::Version;

// ---------- the products from the catalogue ----------

bool Engine::managed(const std::string& id) const
{
    const Product* p = m_config.product(id);
    return p && !p->chosen;
}

void Engine::enlist(const std::string& id)
{
    if (m_config.product(id))
    {
        return;
    }

    Product p;
    p.name = id;
    p.automatic = m_config.automatic;
    p.chosen = true;

    if (const auto it = m_state.products.find(id); it != m_state.products.end() && !it->second.channel.empty())
    {
        p.channel = it->second.channel;
    }

    m_config.products.push_back(std::move(p));
}

void Engine::delist(const std::string& id)
{
    std::erase_if(m_config.products,
                  [&](const Product& p)
                  {
                      return p.chosen && p.name == id;
                  });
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
        const ProductState p = it == m_state.products.end() ? ProductState{} : it->second;
        if (p.installed || p.later || p.last.result == Attempt::Result::Started ||
            p.last.result == Attempt::Result::Opened)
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

// ---------- what the fleet puts here ----------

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

// ---------- what a grant allows ----------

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
    InstallPermit::Facts f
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
        f.grant = m_catalogue->grant(product.name, &f.missing);
    }

    if (const auto it = m_accepted.find(product.name); it != m_accepted.end())
    {
        f.accepted.insert(it->second);
    }

    f.optional = m_config.external.withoutGrant && !product.chosen;
    f.withdrawn = m_catalogue && m_catalogue->withdrawn(product.name);

    Address from;
    if (!a.url.empty() && vendorAddress(a, &from).empty())
    {
        f.server = from.server();
    }

    return f;
}

// ---------- what a person here may do ----------

SoftwareOffer::Facts Engine::offerFacts(const std::string& id, std::string* version) const
{
    const auto known = m_state.products.find(id);
    const ProductState p = known == m_state.products.end() ? ProductState{} : known->second;
    SoftwareOffer::Facts f;
    f.portal = m_config.portal.enabled;
    f.managed = managed(id);
    f.chosen = m_state.chosen.count(id) > 0;
    f.package = m_catalogue ? m_catalogue->find(id) : nullptr;
    f.grant = m_catalogue ? m_catalogue->grant(id) : std::nullopt;
    f.platform = m_host.platform();
    f.groups = m_config.audiences();
    f.installed = p.installed ? p.installed->toString() : std::string();
    f.waiting = p.later.has_value();
    f.paused = m_state.paused;
    f.vendors = m_config.external.enabled;
    f.requests = m_config.report.requests && hasFleet();
    const SettingsKeeper fleet = SettingsKeeper::parse(m_state.settings);
    const auto denied = fleet.denied();
    f.denied = std::find(denied.begin(), denied.end(), id) != denied.end();
    const auto items = fleet.assigned(m_config.locks);
    const auto item = items.find(id);
    f.required = item != items.end() && item->second.required;
    const auto asked = m_state.asked.find(id);
    f.asked = asked != m_state.asked.end() && SoftwareOffer::stands(asked->second, m_host.now());

    if (p.installed)
    {
        f.removal = removalRefusal(id, p);
    }

    if (f.package && f.grant)
    {
        f.target = targetOf(id, *f.grant, version);
    }

    const auto next = Version::parse(*version);
    f.newer = f.target.empty() && p.installed && next && *p.installed < *next;
    return f;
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

    Product p;
    p.name = id;

    if (const Product* mine = m_config.product(id))
    {
        p = *mine;
    }

    ResolveContext ctx
    {
        p.name,
        p.channel,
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

    const Resolution r = resolved(*m_policy, ctx);

    if (r.needsPerson)
    {
        return "goes-back";
    }

    if (!r.target || r.action == Resolution::Action::Blocked)
    {
        return "no-version";
    }

    *version = r.target->toString();
    return PolicyTarget::of(*m_policy, ctx, r).waitsUntil(m_host.now()) ? "not-yet" : "";
}

std::vector<SoftwareStatus> Engine::software() const
{
    std::vector<SoftwareStatus> out;
    const Catalog* c = m_catalogue ? m_catalogue->current() : nullptr;

    if (c)
    {
        for (const Catalog::Package& p : c->packages)
        {
            const auto g = m_catalogue->grant(p.id);
            const bool mine = m_state.chosen.count(p.id) > 0;
            if (mine || (p.listed && p.isFor(m_config.audiences()) && g && g->kind == Grant::Kind::Release &&
                         p.runsOn(m_host.platform())))
            {
                out.push_back(softwareOf(p.id));
            }
        }
    }

    for (const auto& [id, choice] : m_state.chosen)
    {
        if (!c || !c->find(id))
        {
            out.push_back(softwareOf(id));
        }
    }

    return out;
}

SoftwareStatus Engine::softwareOf(const std::string& id) const
{
    SoftwareStatus s;
    s.id = s.name = id;
    const SoftwareOffer::Facts f = offerFacts(id, &s.version);

    if (const Catalog::Package* p = f.package)
    {
        s.name = p->name;
        s.summary = p->summary;
        s.publisher = p->publisher;
        s.icon = p->iconPlain;
        s.tags = p->tags;
        s.top = p->category;

        for (const Catalog::Category& c : m_catalogue->current()->categories)
        {
            if (c.id == p->category)
            {
                s.category = c.name;

                if (!c.parent.empty())
                {
                    s.top = c.parent;
                }
            }
        }
    }

    s.installed = f.installed;
    const SoftwareOffer offer(f);
    s.state = offer.state();
    s.install = offer.install();
    s.remove = offer.remove(true);
    s.request = offer.request();
    s.denied = f.asked && f.denied;
    return s;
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
    const SoftwareStatus s = softwareOf(id);
    if (!s.install.empty())
    {
        *why = SoftwareOffer::text(s.install);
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
    const std::string text = Text::trimmed(Charset::toUtf8(note, m_host.charset())), no = softwareOf(id).request;

    const bool plain = SoftwareOffer::validNote(text);
    if (!plain || !no.empty())
    {
        *why = SoftwareOffer::text(plain ? no : "note");
        return false;
    }

    Json r = Json().set("type", "software_request").set("machine", scopeId()).set("package", id);

    if (!text.empty())
    {
        r.set("note", text);
    }

    State next = m_state;
    next.asked[id] = m_host.now();
    next.report(r.dump());
    return save(std::move(next), why);
}

// ---------- removing ----------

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
    const auto o = Json::parse(p.installer);
    return o ? InstallerSpec::fromJson(*o) : std::nullopt;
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
    std::string version, why;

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

    const ProductState p = m_state.products[id];
    m_host.working("Removing " + id + " " + p.installed->toString());

    if (!p.installer.empty())
    {
        *why = runUninstaller(*installerOf(p), *p.installed);
    }
    else
    {
        Setup setup(m_host, m_folder);
        bool restart = false;
        *why = setup.remove(
            { id, p.installed->toString(), p.installed->toString(), "uninstall", m_config.applications }, &restart);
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
    ProductState& p = next.products[product.name];
    p.removing = false;

    p.last =
    {
        Attempt::Result::Failed, p.installed.value_or(Version()), m_host.now(),
        Charset::toUtf8(message, m_host.charset())
    };

    next.ended(product.name, p.last);
    tellRemoval(product, p.last.version, false, &next);
    return save(std::move(next), why);
}

void Engine::tellRemoval(const Product& product, const Version& version, bool ok, State* next) const
{
    if (!m_membership || !m_config.report.state)
    {
        return;
    }

    Json r = Json()
                 .set("machine", scopeId())
                 .set("platform", platform())
                 .set("agent", Engine::version().toString())
                 .set("product", product.name)
                 .set("from", version.toString());
    r.set("version", version.toString())
        .set("channel", product.channel)
        .set("kind", "uninstall")
        .set("automatic", false);
    r.set("outcome", ok ? "succeeded" : "failed").set("rollback", false).set("ts", base::Time::toIso(m_host.now()));

    if (!ok)
    {
        r.set("error_code", "uninstall");
    }

    next->report(r.dump());
}

// The computer stopped while something was being removed. A package's own record says whether it is gone; a vendor's uninstaller leaves none.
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

// ---------- reports ----------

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

    const Catalog* c = m_catalogue ? m_catalogue->current() : nullptr;
    Json r = Json()
                 .set("type", "software")
                 .set("machine", scopeId())
                 .set("catalog", c ? c->serial : std::int64_t(-1))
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
        r.set("missing", std::move(missing));
    }

    return r;
}

} // namespace updraft::legacy
