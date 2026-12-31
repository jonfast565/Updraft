// The software portal's side of the engine: what the catalogue offers this machine, choosing, removing and asking for
// it.
#include "EngineJob.h"

#include "updraft/agent/AgentEngine.h"
#include "updraft/agent/AppImage.h"
#include "updraft/agent/OpenPrograms.h"
#include "updraft/agent/OwnPackage.h"
#include "updraft/agent/OwnParts.h"
#include "updraft/agent/OwnUpdate.h"
#include "updraft/agent/PackageDesk.h"
#include "updraft/agent/SessionApp.h"
#include "updraft/agent/StoredValues.h"
#include "updraft/agent/VmDesk.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/Fs.h"
#include "updraft/base/ProgressText.h"
#include "updraft/base/Text.h"
#include "updraft/model/SoftwareIcon.h"

#include <algorithm>
#include <filesystem>

namespace updraft::agent
{

using base::Json;
using base::Version;

namespace
{

constexpr const char* kAsked = "portal.asked";       // package -> when somebody here asked for it
constexpr const char* kAssigned = "portal.assigned"; // AssignedRecord
constexpr std::size_t kPageBytes = 400 * 1024;       // well below what one line on the socket may have

Json textList(const std::vector<std::string>& v)
{
    Json out = Json::Array{};

    for (const std::string& s : v)
    {
        out.push(s);
    }

    return out;
}

Json categoriesOf(const Catalog& c)
{
    Json out = Json::Array{};

    for (const Catalog::Category& k : c.categories)
    {
        out.push(Json().set("id", k.id).set("name", k.name).set("parent", k.parent));
    }

    return out;
}

Json collectionsOf(const Catalog& c)
{
    Json out = Json::Array{};

    for (const Catalog::Collection& k : c.collections)
    {
        out.push(
            Json().set("id", k.id).set("name", k.name).set("summary", k.summary).set("packages", textList(k.packages)));
    }

    return out;
}

} // namespace

bool AgentEngine::managed(const std::string& name) const
{
    const auto named = [&](const ProductConfig& p)
    {
        return p.name == name;
    };

    return name == OwnUpdate::kId || std::ranges::any_of(m_config.products, named) ||
           std::ranges::any_of(m_config.packageProducts, named);
}

std::vector<ProductConfig> AgentEngine::allProducts() const
{
    std::vector<ProductConfig> all = m_config.products;

    if (m_own)
    {
        all.push_back(*m_own);
    }

    for (const auto& [id, part] : m_parts)
    {
        all.push_back(part);
    }

    for (const Chosen::Entry* e : m_chosen->all())
    {
        if (e->product.package.empty() && !managed(e->id) && !m_parts.contains(e->id))
        {
            all.push_back(e->product);
        }
    }

    return all;
}

std::vector<ProductConfig> AgentEngine::systemProducts() const
{
    std::vector<ProductConfig> all = m_config.packageProducts;

    for (const Chosen::Entry* e : m_chosen->all())
    {
        if (!e->product.package.empty() && !managed(e->id) && m_catalogue->grant(e->id, m_now()))
        {
            all.push_back(e->product);
        }
    }

    return all;
}

std::vector<std::string> AgentEngine::productNames() const
{
    std::vector<std::string> names;

    for (const ProductConfig& p : allProducts())
    {
        names.push_back(p.name);
    }

    return names;
}

std::string AgentEngine::systemManager() const
{
    return packageWork() && packageWork()->kind() ? PackageManager::name(*packageWork()->kind()) : std::string();
}

// Most fleets have none at first: that one is missing is nothing to report.
void AgentEngine::fetchCatalogue(std::function<void()> then)
{
    const std::string path = Catalog::beside(m_config.policyPath);

    auto callback = [this, path, then = std::move(then)](base::Result<FetchedFile> f)
    {
        if (!f && f.error().kind != base::Error::Kind::NotFound)
        {
            log("warn", {}, "no catalogue from the update source: " + f.error().message);
        }

        if (!f || f->notModified)
        {
            return then();
        }

        auto onCatalogueSignature = [this, file = *f, then](base::Result<FetchedFile> sig)
        {
            const std::string why = sig ? m_catalogue->take(file.bytes, sig->bytes, file.etag, m_now())
                                        : "no signature of the catalogue: " + sig.error().message;
            if (!why.empty())
            {
                log("warn", {}, why);
            }
            else
            {
                refreshChoices();
                m_icons->keepOnly(m_catalogue->icons());
            }

            then();
        };

        m_source->fetchPolicyFile(path + ".sig", {}, std::move(onCatalogueSignature));
    };

    m_source->fetchPolicyFile(path, m_catalogue->etag(), std::move(callback));
}

// Names, and where releases come from, may have changed in the catalogue.
void AgentEngine::refreshChoices()
{
    for (const Chosen::Entry* e : m_chosen->all())
    {
        const Catalog::Package* package = m_catalogue->find(e->id);
        const auto grant = package ? m_catalogue->grant(e->id, m_now()) : std::nullopt;
        const bool system = !e->product.package.empty();

        if (!grant || system != (grant->kind == Grant::Kind::System))
        {
            continue;
        }

        const std::string name = grant->systemName(systemManager());
        if (!system || !name.empty())
        {
            m_chosen->add(*package, *grant, e->by, name, m_now());
        }
    }

    refreshOwn();
    softwareChanged();
}

void AgentEngine::refreshOwn()
{
    refreshParts();

    const auto grant = m_catalogue->grant(OwnUpdate::kId, m_now());
    const std::string why = grant ? OwnUpdate::refusalText(OwnUpdate::refusal(m_config)) : std::string();

    if (!why.empty() && why != m_ownSaid)
    {
        log("warn", OwnUpdate::kId, why);
    }

    m_ownSaid = why;
    m_own = OwnUpdate::product(m_config, grant);

    if (!m_own || m_selfUpdate->holding())
    {
        return;
    }

    noteOwnVersion();

    const std::string bad = m_db.setting(std::string("self.bad.") + OwnUpdate::kId);
    if (!bad.empty())
    {
        m_failedTarget[OwnUpdate::kId] = bad; // it was put back once: not tried again by itself
    }
}

// What is installed is this program. Only a change of it counts: a package that holds another version than its label
// says would otherwise be installed again and again.
void AgentEngine::noteOwnVersion()
{
    constexpr const char* kLast = "self.running";
    const std::string now = OwnUpdate::running().toString();
    ProductRecord rec = m_db.product(OwnUpdate::kId).value_or(ProductRecord{});

    if (!rec.installedVersion.empty() && m_db.setting(kLast) == now)
    {
        return;
    }

    m_db.setSetting(kLast, now);

    if (rec.installedVersion == now)
    {
        return;
    }

    rec.name = OwnUpdate::kId;
    rec.installedVersion = now;
    rec.previousVersion.clear();
    rec.installDir = m_own->installDir;
    m_db.upsertProduct(rec);
}

// One that is here is kept up to date once it is granted; one that isn't comes only when somebody chooses or assigns
// it.
void AgentEngine::refreshParts()
{
    m_parts.clear();

    for (const OwnParts::Part& part : OwnParts::all())
    {
        const std::string id = part.id;
        const auto grant = managed(id) ? std::nullopt : m_catalogue->grant(id, m_now());
        const auto place = OwnParts::place(part, m_config);
        const Chosen::Entry* chosen = m_chosen->find(id);

        if (!grant || grant->kind != Grant::Kind::Release || !place || place->msi)
        {
            continue; // a newer .msi updates that one
        }

        if (!chosen && !(m_config.ownUpdate.enabled && place->here()))
        {
            continue;
        }

        ProductConfig config = chosen ? chosen->product : ProductConfig{};
        config.name = id;
        config.repo = RepoRef::parse(grant->repo);
        config.installDir = place->dir;

        m_parts[id] = std::move(config);

        if (const std::string bad = m_db.setting("self.bad." + id); !bad.empty())
        {
            m_failedTarget[id] = bad;
        }

        if (!hasJobFor(id))
        {
            notePart(id, place->dir, place->version);
        }
    }
}

// As noteOwnVersion(): somebody may have put another version there, but only a change of what is there counts.
void AgentEngine::notePart(const std::string& id, const std::string& dir, const std::string& version)
{
    const std::string key = "part.seen." + id;

    if (version.empty() || m_db.setting(key) == version)
    {
        return;
    }

    m_db.setSetting(key, version);

    ProductRecord rec = m_db.product(id).value_or(ProductRecord{});

    if (rec.installedVersion == version)
    {
        return;
    }

    rec.name = id;
    rec.installedVersion = version;
    rec.previousVersion.clear();
    rec.installDir = dir;
    m_db.upsertProduct(rec);
}

std::string AgentEngine::platformFor(const std::string& product) const
{
    return product == OwnUpdate::kId && m_own ? OwnPackage::platform(m_config) : m_config.platform;
}

std::optional<ExternalResult> AgentEngine::openPart(const std::string& product) const
{
    if (product == OwnUpdate::kId && m_own && OwnPackage::isIt(m_config))
    {
        return openOwnProgram();
    }

    const OwnParts::Part* part = OwnParts::find(product);
    const auto place = part && part->closedFirst ? OwnParts::place(*part, m_config) : std::nullopt;

    if (!place || !place->here() || !OpenPrograms::under(place->program))
    {
        return std::nullopt;
    }

    ExternalResult result;
    result.inUse = place->program;
    result.error = product + " is open";

    return result;
}

// Windows Installer replaces an open program at the next restart only, so everything but this agent is closed first.
std::optional<ExternalResult> AgentEngine::openOwnProgram() const
{
    for (const std::string& folder : OwnPackage::folders(m_config))
    {
        const std::string open = OpenPrograms::first(folder, base::Process::currentPid());
        if (!open.empty())
        {
            ExternalResult result;
            result.inUse = open;
            result.error = base::Fs::utf8(base::Fs::path(open).filename()) + " is open";

            return result;
        }
    }

    return std::nullopt;
}

std::string AgentEngine::windowProgram() const
{
    if (OwnPackage::isIt(m_config))
    {
        return OwnPackage::window(m_config);
    }

    const auto place = OwnParts::place(*OwnParts::find(OwnParts::kWindow), m_config);

    return place ? place->program : std::string();
}

bool AgentEngine::windowWaits() const
{
    if (pending(OwnParts::kWindow).reason() == "in-use")
    {
        return true;
    }

    return OwnPackage::isIt(m_config) && pending(OwnUpdate::kId).reason() == "in-use" &&
           OpenPrograms::under(windowProgram());
}

// The window closes itself for its update as soon as nobody needs it, so it isn't kept waiting for long.
std::chrono::milliseconds AgentEngine::openAppInterval() const
{
    const bool window = windowWaits() || !m_db.setting("window.back").empty();

    return window ? std::min(m_openAppInterval, std::chrono::milliseconds(10000)) : m_openAppInterval;
}

void AgentEngine::bringWindowBack()
{
    constexpr const char* kBack = "window.back";

    if (windowWaits())
    {
        m_db.setSetting(kBack, "1");
        return;
    } // it was open when its update came

    const bool updating = hasJobFor(OwnParts::kWindow) || hasJobFor(OwnUpdate::kId) || m_selfUpdate->holding() ||
                          pending(OwnUpdate::kId).reason() == "in-use";
    if (m_db.setting(kBack).empty() || updating)
    {
        return;
    }

    m_db.setSetting(kBack, {});

    const std::string program = windowProgram();
    if (program.empty() || OpenPrograms::under(program))
    {
        return;
    }

    const std::string why = m_openWindow ? m_openWindow() : SessionApp::start(m_config.scope, m_config.ipcName);
    if (!why.empty())
    {
        log("info", OwnParts::kWindow, "its window was not opened again: " + why);
    }
}

// One and the same process has to be there for a while: a service that ends is started again and again by the system.
std::string AgentEngine::staysUp(const std::string& folder, const std::atomic<bool>& stop) const
{
    using Clock = std::chrono::steady_clock;
    const auto lasts = std::chrono::milliseconds(m_config.ownUpdate.confirmMs);
    const auto most = std::chrono::milliseconds(m_config.ownUpdate.timeoutMs);
    const auto start = Clock::now();
    auto since = start;
    std::vector<std::int64_t> before;

    while (!stop && Clock::now() - start < most)
    {
        const std::vector<std::int64_t> now = OpenPrograms::in(folder);

        const auto matches = [&](std::int64_t pid)
        {
            return std::ranges::find(before, pid) != before.end();
        };

        const bool same = std::ranges::any_of(now, matches);
        if (!same)
        {
            since = Clock::now();
        }
        else if (Clock::now() - since >= lasts)
        {
            return {};
        }

        before = now;
        std::this_thread::sleep_for(std::chrono::milliseconds(200));
    }

    return before.empty() ? "it does not start" : "it does not stay up";
}

void AgentEngine::softwareFailed(const std::string& product, const std::string& kind)
{
    if (m_catalogue->find(product) || m_chosen->find(product))
    {
        m_softwareFailed[product] = kind;
    }
}

void AgentEngine::softwareChanged()
{
    emitEvent("softwareChanged", Json::Object{});
    maybeQueueSoftware();
}

std::string AgentEngine::offerRefusal(const std::string& product) const
{
    if (!m_catalogue->find(product))
    {
        return "no-product";
    }

    const auto grant = m_catalogue->grant(product, m_now());

    if (!grant)
    {
        return "not-granted";
    }

    if (product == OwnParts::kConsole && !consoleLacks().empty())
    {
        return consoleLacks();
    }

    return grant->kind == Grant::Kind::System ? "system-package" : "";
}

bool AgentEngine::installLater(const fleet::Command& command)
{
    constexpr std::size_t kMost = 32;
    if (m_late.size() >= kMost)
    {
        return false;
    }

    m_late.push_back({ command, m_commandApprovedBy, m_checking });

    const auto path = [this]
    {
        checkNow();
    };

    m_scheduler->post(path);
    return true;
}

std::string AgentEngine::choose(const std::string& product, Chosen::By by)
{
    if (const std::string why = offerRefusal(product); !why.empty())
    {
        return why;
    }

    m_chosen->add(*m_catalogue->find(product), *m_catalogue->grant(product, m_now()), by, {}, m_now());
    record("info", product,
           by == Chosen::By::Fleet ? "chosen for this machine by an approved command"
                                   : "chosen by somebody at this machine");

    if (OwnParts::find(product))
    {
        refreshParts(); // where it goes
    }

    return {};
}

// After a restart: what was only about to be installed when the agent stopped.
void AgentEngine::dropUnfinishedChoices()
{
    for (const Chosen::Entry* e : m_chosen->all())
    {
        if (installedOf(e->id).empty() && pending(e->id).empty())
        {
            m_chosen->forget(e->id);
        }
    }

    // an application that was removed for good, when only the clearing up is missing
    std::error_code ec;
    for (std::filesystem::directory_iterator it(base::Fs::path(m_config.stateDir + "/applications"), ec), end;
         !ec && it != end; it.increment(ec))
    {
        if (vendorRecord(base::Fs::utf8(it->path().filename())).size() == 0)
        {
            base::Fs::removeTree(base::Fs::utf8(it->path()) + "/removed");
        }
    }
}

// The first install of something chosen did not work out: it is offered again, not tried again and again.
void AgentEngine::forgetFailedChoice(const std::string& product)
{
    if (m_chosen->find(product) && installedOf(product).empty() && pending(product).empty() && !hasJobFor(product))
    {
        m_chosen->forget(product);
    }
}

// The last version of a system package that was here: an older one after its removal is going back, too.
void AgentEngine::rememberVersion(const std::string& product, const std::string& version)
{
    const std::string key = PackageProducts::hadKey(product);
    if (!version.empty() && version != "unknown" && m_db.setting(key) != version)
    {
        m_db.setSetting(key, version);
    }
}

void AgentEngine::rememberVersions(const PackageJob::Result& result)
{
    const auto names = m_catalogue->systemNames(systemManager(), m_now());
    for (const auto* versions : { &result.before, &result.versions })
    {
        for (const auto& [package, version] : *versions)
        {
            rememberPackage(package, version, names);
        }
    }
}

// names: package -> the product it is in the catalogue.
void AgentEngine::rememberPackage(const std::string& package, const std::string& version,
                                  const std::map<std::string, std::string>& names)
{
    if (const auto it = names.find(package); it != names.end())
    {
        rememberVersion(it->second, version);
    }

    for (const ProductConfig& product : systemProducts())
    {
        if (product.package == package)
        {
            rememberVersion(product.name, version);
        }
    }
}

// What a package manager says is installed. Something a person here chose and took off again by hand stays off.
bool AgentEngine::systemInstalled(const std::string& product, const std::string& version)
{
    rememberVersion(product, version);

    std::string& known = m_systemVersions[product];
    const Chosen::Entry* entry = m_chosen->find(product);
    const std::string before = known.empty() && entry ? entry->systemVersion : known;
    known = version;

    if (!entry || before == version)
    {
        return true;
    }

    if (version.empty() && entry->by == Chosen::By::Person)
    {
        record("info", product, "it was removed on this machine: no longer kept up to date");
        m_chosen->forget(product);
        softwareChanged();
        return false;
    }

    m_chosen->setSystemVersion(product, version);
    softwareChanged();
    return true;
}

// A signed packages command changed something the catalogue has: from now on it is one of this machine's packages, or
// no longer.
void AgentEngine::systemChanged(const fleet::Packages& p, const PackageJob::Result& r)
{
    rememberVersions(r);

    if (r.outcome != "applied" || (p.op != fleet::Packages::Op::Install && p.op != fleet::Packages::Op::Remove))
    {
        return;
    }

    const auto names = m_catalogue->systemNames(systemManager(), m_now());
    for (const auto& ref : p.packages)
    {
        const auto it = names.find(ref.name);

        if (it == names.end() || managed(it->second))
        {
            continue;
        }

        const std::string& id = it->second;

        m_systemVersions.erase(id);

        if (p.op == fleet::Packages::Op::Remove)
        {
            m_chosen->forget(id);
            continue;
        }

        m_chosen->add(*m_catalogue->find(id), *m_catalogue->grant(id, m_now()), Chosen::By::Fleet, ref.name, m_now());

        if (const auto found = r.versions.find(ref.name); found != r.versions.end())
        {
            systemInstalled(id, found->second);
        }
    }

    softwareChanged();
}

AgentEngine::Here AgentEngine::here() const
{
    Here here
    {
        storedPolicy(),
        systemManager()
    };

    if (here.policy && !here.policy->refusal(m_config.minPolicySerial, m_now()).empty())
    {
        here.policy.reset();
    }

    return here;
}

std::string AgentEngine::installedOf(const std::string& id) const
{
    if (const Chosen::Entry* entry = m_chosen->find(id); entry && !entry->product.package.empty())
    {
        return entry->systemVersion;
    }

    if (const auto it = m_systemVersions.find(id); it != m_systemVersions.end())
    {
        return it->second;
    }

    const auto rec = m_db.product(id);

    return rec ? rec->installedVersion : std::string();
}

// The version the policy has for this machine now, "" with the reason when there is none.
std::string AgentEngine::targetOf(const Catalog::Package& p, const Grant& g, const Here& h, std::string* version) const
{
    if (!h.policy)
    {
        return "policy";
    }

    ProductConfig pc;
    pc.name = p.id;
    const ResolveContext ctx = resolveContext(pc);

    if (g.kind == Grant::Kind::System)
    {
        if (g.systemName(h.manager).empty())
        {
            return "other-platform";
        }

        *version = h.policy->packageTarget(ctx).version;

        return version->empty() ? "no-version" : "";
    }

    const Resolution res = resolved(*h.policy, ctx);

    if (res.needsPerson)
    {
        return "goes-back";
    }

    if (!res.target || res.action == Resolution::Action::Blocked)
    {
        return "no-version";
    }

    *version = res.target->toString();

    return PolicyTarget::of(*h.policy, ctx, res).waitsUntil(m_now()) ? "not-yet" : "";
}

AgentEngine::Offer AgentEngine::offerOf(const std::string& id, const Here& h) const
{
    SoftwareOffer::Facts facts = removalFacts(id);
    const Chosen::Entry* mine = m_chosen->find(id);
    facts.grant = m_catalogue->grant(id, m_now());
    Offer currentOffer;
    currentOffer.id = id;
    currentOffer.system =
        facts.grant ? facts.grant->kind == Grant::Kind::System : mine && !mine->product.package.empty();
    currentOffer.installed = facts.installed;

    if (facts.package && facts.grant)
    {
        facts.target = targetOf(*facts.package, *facts.grant, h, &currentOffer.version);
    }

    const auto now = Version::parse(currentOffer.installed);
    const auto next = Version::parse(currentOffer.version);

    facts.newer = !currentOffer.system && now && next && *now < *next && facts.target.empty();

    if (facts.grant && facts.grant->kind == Grant::Kind::System)
    {
        facts.system = systemRefusal(*facts.grant);
    }
    else if (id == OwnParts::kConsole)
    {
        facts.system = consoleLacks();
    }

    facts.asked = askedLately(id);
    facts.denied = m_settings->denied(id);

    const PendingRelease ready = pending(id);

    facts.waiting = !ready.empty() && !HoldRule::fetchedAhead(ready.reason());

    const SoftwareOffer offer(std::move(facts));

    currentOffer.install = offer.install();
    currentOffer.remove = offer.remove(true);
    currentOffer.request = offer.request();
    currentOffer.assign = offer.assign();
    currentOffer.state = offer.state();
    return currentOffer;
}

SoftwareOffer::Facts AgentEngine::removalFacts(const std::string& id) const
{
    const Chosen::Entry* mine = m_chosen->find(id);
    SoftwareOffer::Facts facts;
    facts.portal = m_config.portal.enabled;
    facts.working = hasJobFor(id) || (packageWork() && packageWork()->holdsLabel(id));
    facts.managed = managed(id);
    facts.chosen = mine != nullptr;
    const auto assigned = m_settings->assigned();
    const auto it = assigned.find(id);
    const OwnParts::Part* part = OwnParts::find(id);
    facts.required =
        (it != assigned.end() && it->second.required) || (part && part->staysUp); // a whole fleet needs its server
    facts.package = m_catalogue->find(id);
    facts.platform = m_config.platform;
    facts.groups = m_config.audiences();
    facts.installed = installedOf(id);
    facts.paused = m_paused;
    facts.vendors = m_config.externalInstallers.enabled;
    facts.requests = m_config.report.requests && !m_config.report.url.empty();

    if (facts.installed.empty())
    {
        return facts;
    }

    if (!mine || mine->product.package.empty())
    {
        facts.removal = Removal::refusal(m_db, id);
    }
    else
    {
        facts.removal =
            packageWork()
                ? packageWork()->refusal({ fleet::Packages::Op::Remove, { { mine->product.package, {} } } }, true)
                : "packages-off";
    }

    return facts;
}

// The package that brought this agent on Windows holds Updraft Fleet, too.
bool AgentEngine::isInOwnPackage(const std::string& product) const
{
    if (product != OwnParts::kConsole || !OwnPackage::isIt(m_config))
    {
        return false;
    }

    const auto place = OwnParts::place(*OwnParts::find(product), m_config);

    return place && !place->here();
}

// Nothing is fetched: it gets the version of this agent, and both are updated together from then on.
void AgentEngine::phaseFeature(Job& j)
{
    if (!consoleLacks().empty())
    {
        failJob("verify", SoftwareOffer::text(consoleLacks()));
        return;
    }

    j.phase = "install";
    progress(j, "install", 0, "Windows Installer adds it");

    auto install = [this, id = j.id, config = m_config]
    {
        uds::RunResult result;
        result.error = OwnPackage::addFleet(config);
        result.ok = result.error.empty();

        auto report = [this, id, result]
        {
            onInstallDone(id, result);
        };

        m_scheduler->post(std::move(report));
    };

    j.thread = std::thread(std::move(install));
}

// Asked again with each check: somebody may have installed a desktop or updated the system.
const std::string& AgentEngine::consoleLacks() const
{
    if (!m_consoleLacks)
    {
        m_consoleLacks = ConsoleNeeds::lacks(ConsoleNeeds::look(m_config.platform, m_config.system));
    }

    return *m_consoleLacks;
}

std::string AgentEngine::systemRefusal(const Grant& g) const
{
    if (!m_packages || !m_packages->products())
    {
        return "packages-off";
    }

    const std::string name = g.systemName(systemManager());

    return name.empty() ? "other-platform" : packageWork()->refusal({ fleet::Packages::Op::Install, { { name, {} } } });
}

bool AgentEngine::askedLately(const std::string& id) const
{
    const auto asked = Json::parse(m_db.setting(kAsked));
    const auto at = asked ? base::Time::parseIso((*asked)[id].asString()) : std::nullopt;

    return at && SoftwareOffer::stands(*at, m_now());
}

void AgentEngine::addShown(const Catalog& catalog, const Here& machine, std::vector<std::string>* ids) const
{
    for (const Catalog::Package& package : catalog.packages)
    {
        if (package.id == OwnUpdate::kId)
        {
            continue; // it keeps itself up to date: nothing to choose here
        }

        const auto grant = m_catalogue->grant(package.id, m_now());
        const bool here = grant &&
                          (grant->kind == Grant::Kind::Release || !grant->systemName(machine.manager).empty()) &&
                          package.runsOn(m_config.platform);
        if (m_chosen->find(package.id) ||
            (package.listed && package.isFor(m_config.audiences()) && (here || !installedOf(package.id).empty())))
        {
            ids->push_back(package.id);
        }
    }
}

// Somebody looking for software sees what could ever be installed here, and everything that is.
std::vector<std::string> AgentEngine::shownPackages(const Here& machine) const
{
    std::vector<std::string> ids;

    if (const Catalog* catalog = m_catalogue->current())
    {
        addShown(*catalog, machine, &ids);
    }

    for (const Chosen::Entry* entry : m_chosen->all())
    {
        if (!m_catalogue->find(entry->id))
        {
            ids.push_back(entry->id);
        }
    }

    return ids;
}

Json AgentEngine::summaryOf(const std::string& id, const Here& h) const
{
    const Offer offer = offerOf(id, h);
    const Catalog::Package* package = m_catalogue->find(id);
    const Chosen::Entry* mine = m_chosen->find(id);
    Json json;

    json.set("id", id)
        .set("name", package ? package->name
                     : mine  ? mine->name
                             : id)
        .set("state", offer.state)
        .set("installed", offer.installed)
        .set("version", offer.version)
        .set("install", offer.install)
        .set("remove", offer.remove)
        .set("request", offer.request)
        .set("system", offer.system);

    if (const auto it = m_softwareFailed.find(id); it != m_softwareFailed.end())
    {
        json.set("failed", it->second);
    }

    if (askedLately(id) && m_settings->denied(id))
    {
        json.set("declined", true);
    }

    if (package)
    {
        json.set("summary", package->summary)
            .set("publisher", package->publisher)
            .set("category", package->category)
            .set("icon", package->icon)
            .set("tags", textList(package->tags));
    }

    return json;
}

Json AgentEngine::portal(std::size_t offset) const
{
    const Here currentHere = here();
    const std::vector<std::string> ids = shownPackages(currentHere);
    Json packages = Json::Array{};
    std::size_t bytes = 0;
    std::size_t at = std::min(offset, ids.size());

    for (; at < ids.size() && bytes < kPageBytes; ++at)
    {
        const Json one = summaryOf(ids[at], currentHere);

        bytes += one.dump().size();
        packages.push(one);
    }

    Json json;

    json.set("enabled", m_config.portal.enabled)
        .set("serial", double(m_catalogue->serial()))
        .set("total", double(ids.size()))
        .set("packages", std::move(packages));

    if (at < ids.size())
    {
        json.set("next", double(at));
    }

    const Catalog* catalog = m_catalogue->current();

    if (offset > 0 || !catalog)
    {
        return json;
    }

    json.set("categories", categoriesOf(*catalog)).set("collections", collectionsOf(*catalog));

    if (catalog->expired(m_now()))
    {
        json.set("expired", true);
    }

    return json;
}

Json AgentEngine::portalPackage(const std::string& id) const
{
    const Here currentHere = here();

    const std::vector<std::string> shown = shownPackages(currentHere);
    if (std::ranges::find(shown, id) == shown.end())
    {
        return {};
    }

    Json summary = summaryOf(id, currentHere);

    if (const Catalog::Package* package = m_catalogue->find(id))
    {
        summary.set("description", package->description).set("homepage", package->homepage);
    }

    if (const Chosen::Entry* mine = m_chosen->find(id))
    {
        summary.set("by", Chosen::byName(mine->by)).set("since", StoredValues::timeText(mine->since));
    }

    if (const auto grant = m_catalogue->grant(id, m_now()); grant && grant->vendor)
    {
        summary.set("licenses", textList(grant->vendor->licenses));
    }

    return summary;
}

Json AgentEngine::portalIcon(const std::string& icon)
{
    if (!m_catalogue->icons().contains(icon))
    {
        return {};
    }

    const SoftwareIcons::Answer answer = m_icons->get(icon, m_now());
    Json json = Json().set("icon", icon);

    if (answer.coming)
    {
        json.set("coming", true);
    }

    if (!answer.png.empty())
    {
        json.set("png", base::Crypto::toBase64(answer.png));
    }

    return json;
}

std::string AgentEngine::portalInstall(const std::string& id)
{
    const Here currentHere = here();
    const Offer offer = offerOf(id, currentHere);

    if (!offer.install.empty())
    {
        return offer.install;
    }

    m_softwareFailed.erase(id);

    if (!offer.system)
    {
        std::string why;

        if (install(id, offer.version, &why))
        {
            return {};
        }

        record("warn", id, "not installed: " + why);
        return "failed";
    }

    const auto grant = m_catalogue->grant(id, m_now());
    const Chosen::Entry* entry = m_chosen->add(*m_catalogue->find(id), *grant, Chosen::By::Person,
                                               grant->systemName(currentHere.manager), m_now());

    record("info", id, "chosen by somebody at this machine");

    const std::string why = installSystem(*entry, { offer.version, {} });

    if (!why.empty())
    {
        forgetFailedChoice(id);
        softwareFailed(id, "install");
    }

    softwareChanged();
    return why;
}

std::string AgentEngine::installSystem(const Chosen::Entry& e, const PackageTarget& target)
{
    auto onInstalled = [this, id = e.id](const PackageJob::Result& r)
    {
        if (r.outcome != "applied")
        {
            forgetFailedChoice(id);
            softwareFailed(id, "install");
        }

        softwareChanged();

        if (!busy())
        {
            notifyIdle();
        }
    };

    return m_packages->products()->installNow(e.product, target, m_now(), std::move(onInstalled));
}

std::string AgentEngine::portalRequest(const std::string& id, const std::string& note)
{
    const std::string text = base::Text::trimmed(note);

    if (!SoftwareOffer::validNote(text))
    {
        return "note";
    }

    if (const std::string why = offerOf(id, here()).request; !why.empty())
    {
        return why;
    }

    Json json = Json().set("type", "software_request").set("machine", machineHash()).set("package", id);

    if (!text.empty())
    {
        json.set("note", text);
    }

    queueRecord(json);

    const auto before = Json::parse(m_db.setting(kAsked));
    Json asked = before && before->isObject() ? *before : Json();

    m_db.setSetting(kAsked, asked.set(id, StoredValues::timeText(m_now())).dump());
    record("info", id, "somebody at this machine asked for it");
    softwareChanged();
    return {};
}

AssignedRecord AgentEngine::assignedRecord() const
{
    return AssignedRecord::parse(m_db.setting(kAssigned));
}

std::string AgentEngine::assignedWhy(const std::string& id, const AssignedSoftware::Item& item, const Here& h) const
{
    if (const std::string why = assignedRecord().why(id, item); !why.empty())
    {
        return why;
    }

    const std::string why = offerOf(id, h).assign;

    if (why == "working")
    {
        return {};
    }

    return why.empty() && !deferralReason().empty() ? "held" : why;
}

// As a signed install would, but it obeys whatever holds an automatic one: the window, a pause, the publisher's dates.
void AgentEngine::followAssigned()
{
    const auto items = m_settings->assigned();
    AssignedRecord record = assignedRecord();
    const std::string before = record.dump();

    record.keepOnly(items);

    const Here currentHere = items.empty() ? Here{} : here();
    const bool held = !deferralReason().empty();

    const auto save = [&]
    {
        if (record.dump() != m_db.setting(kAssigned))
        {
            m_db.setSetting(kAssigned, record.dump());
        }
    };

    for (const auto& [id, item] : items)
    {
        if (!installedOf(id).empty())
        {
            record.here(id, item);
            keepAssigned(id);
            continue;
        }

        const bool due = !held && pending(id).empty() && record.due(id, item, m_now());
        const Offer offer = due ? offerOf(id, currentHere) : Offer{};

        if (!due || !offer.assign.empty())
        {
            continue;
        }

        record.trying(id, item, m_now());
        save(); // first: an installer that takes the machine down counts too
        putAssigned(id, offer);
    }

    save();

    if (!items.empty() || record.dump() != before)
    {
        maybeQueueSoftware();
    }
}

void AgentEngine::keepAssigned(const std::string& id)
{
    const Chosen::Entry* entry = m_chosen->find(id);
    const auto grant = m_catalogue->grant(id, m_now());

    if (managed(id) || !grant || (entry && entry->by == Chosen::By::Fleet))
    {
        return;
    }

    m_chosen->add(*m_catalogue->find(id), *grant, Chosen::By::Fleet, grant->systemName(systemManager()), m_now());
}

void AgentEngine::putAssigned(const std::string& id, const Offer& offer)
{
    record("info", id, "the fleet puts it on this machine");
    m_softwareFailed.erase(id);

    std::string why;

    if (!offer.system)
    {
        if (!installFor(Chosen::By::Fleet, id, offer.version, &why))
        {
            log("warn", id, "not installed: " + why);
        }

        return;
    }

    const auto grant = m_catalogue->grant(id, m_now());
    const Chosen::Entry* entry =
        m_chosen->add(*m_catalogue->find(id), *grant, Chosen::By::Fleet, grant->systemName(systemManager()), m_now());
    if (why = installSystem(*entry, { offer.version, {} }); !why.empty())
    {
        forgetFailedChoice(id);
        softwareFailed(id, "install");
    }
}

std::string AgentEngine::portalRemove(const std::string& id)
{
    if (const std::string why = removeRefusal(id, true); !why.empty())
    {
        return why;
    }

    return uninstall(id, {}, nullptr);
}

std::string AgentEngine::uninstall(const std::string& product, const std::string& command, bool* later)
{
    if (const std::string why = removeRefusal(product, false); !why.empty())
    {
        return why;
    }

    m_softwareFailed.erase(product);

    const Chosen::Entry* entry = m_chosen->find(product);
    if (entry && !entry->product.package.empty())
    {
        if (later)
        {
            *later = true;
        }

        removeSystem(product, command);
        return {};
    }

    std::string why;

    if (enqueue({ product, installedOf(product), "uninstall" }, &why))
    {
        return {};
    }

    record("warn", product, "not removed: " + why);
    return "failed";
}

void AgentEngine::removeSystem(const std::string& product, const std::string& command)
{
    PackageRunner::Extras extras;
    extras.ownYes = true; // whatever became of its grant: it goes

    const fleet::Packages packages
    {
        fleet::Packages::Op::Remove,
        { { m_chosen->find(product)->product.package, {} } }
    };

    auto done = [this, product, command](const PackageJob::Result& r)
    {
        const bool ok = r.outcome == "applied";

        rememberVersions(r);

        if (ok)
        {
            m_chosen->forget(product);
            m_systemVersions.erase(product);
        }
        else
        {
            softwareFailed(product, "remove");
        }

        record(ok ? "info" : "warn", product,
               ok ? "removed" : "not removed: " + r.code + (r.detail.empty() ? "" : " (" + r.detail + ")"));

        if (!command.empty())
        {
            m_packages->report(command, r);
        }

        softwareChanged();

        if (!busy())
        {
            notifyIdle();
        }
    };

    packageWork()->submit(product, packages, extras, std::move(done));
    softwareChanged();
}

bool AgentEngine::removing(const std::string& product) const
{
    const auto it = [&](const Spec& s)
    {
        return s.product == product && s.kind == "uninstall";
    };

    return (m_job && it(m_job->spec)) || std::ranges::any_of(m_queue, it);
}

void AgentEngine::phaseRemove(Job& j)
{
    j.phase = "remove";
    progress(j, "remove", 0, "Removing " + j.spec.product);

    Removal::Work otherWork
    {
        j.id,
        j.spec.product,
        j.spec.version,
        dbPath(),
        m_config.platform.substr(0, m_config.platform.find('-')),
        m_config,
        &j.cancel
    };

    auto work = [this, otherWork = std::move(otherWork)]
    {
        Removal::Host host;

        host.line = [this, id = otherWork.job](const std::string& l)
        {
            auto showLine = [this, l](Job& j)
            {
                jobLine(j, l);
            };

            postToJob(id, std::move(showLine));
        };

        host.progress = [this, id = otherWork.job](int i, int n, const std::string& d)
        {
            auto showOperation = [this, i, n, d](Job& j)
            {
                progress(j, "remove", n > 0 ? double(i) / n : 0, d, Json().set("opIndex", i).set("opCount", n));
            };

            postToJob(id, std::move(showOperation));
        };

        const Removal::Result result = Removal::run(otherWork, host);

        auto finishJobNow = [this, result](Job&)
        {
            finishRemoval(result);
        };

        postToJob(otherWork.job, std::move(finishJobNow));
    };

    j.thread = std::thread(std::move(work));
}

// When it worked, the worker has already forgotten the product, in one step with the job: here it is only said.
void AgentEngine::finishRemoval(const Removal::Result& r)
{
    if (!r.ok)
    {
        return finishJob(false, r.rolledBack ? "rolledback" : "failed", r.error);
    }

    Job& job = *m_job;

    job.joinWorker();

    const std::string product = job.spec.product;

    m_db.updateJob(job.id, "succeeded", "done", 1); // progress may have been written after the worker's last word

    for (const std::string& w : r.warnings)
    {
        log("warn", product, w);
    }

    m_pauseUntil.erase(leaseKey({ job.spec.logId, 0 }));
    m_pauseUntil.erase(leaseKey({ {}, job.id }));

    const auto hasProduct = [&](const Spec& s)
    {
        return s.product == product;
    };

    std::erase_if(m_queue, hasProduct);
    m_targetInfo.erase(product);
    m_lastResolution.erase(product);
    m_failedTarget.erase(product);
    packageCache().prune(product, {}, 0);
    queueReport(job, "succeeded", {});

    const double seconds = job.clock.elapsedMs() / 1000.0;

    record("info", product, job.spec.version + " removed in " + base::ProgressText::duration(seconds));
    emitEvent("jobFinished", jobFinishedEvent(job, true, "succeeded", {}, seconds));
    endInstallLog(job, "succeeded");
    jobGone();
    m_chosen->forget(product);
    softwareChanged();
    emitEvent("stateChanged", status());
    maybeQueueState();
    pump();

    if (!busy())
    {
        notifyIdle();
    }
}

// What was chosen here and which catalogue this machine has, when that changed and once a day.
void AgentEngine::maybeQueueSoftware()
{
    if (m_config.report.url.empty() || !m_config.report.software)
    {
        return;
    }

    Json packages = Json::Array{};

    for (const Chosen::Entry* e : m_chosen->all())
    {
        if (const std::string installed = installedOf(e->id); !installed.empty())
        {
            packages.push(Json()
                              .set("id", e->id)
                              .set("kind", e->product.package.empty() ? "release" : "system")
                              .set("version", installed)
                              .set("by", Chosen::byName(e->by)));
        }
    }

    Json json = Json()
                    .set("type", "software")
                    .set("machine", machineHash())
                    .set("catalog", double(m_catalogue->serial()))
                    .set("manager", systemManager())
                    .set("packages", std::move(packages));
    Json missing = Json::Object{};

    const auto items = m_settings->assigned();
    const Here currentHere = items.empty() ? Here{} : here();
    for (const auto& [id, item] : items)
    {
        if (installedOf(id).empty())
        {
            missing.set(id, Json().set("number", item.number).set("why", assignedWhy(id, item, currentHere)));
        }
    }

    if (missing.size() > 0)
    {
        json.set("missing", std::move(missing));
    }

    const std::string sig = base::Crypto::sha256Hex(m_config.report.url + json.dump());
    const base::TimePoint now = base::Time::now();

    const auto last = StoredValues::time(m_db.setting("software.report.ts"));
    if (sig == m_db.setting("software.report.sig") && last && now - *last < std::chrono::hours(24))
    {
        return;
    }

    m_db.setSetting("software.report.sig", sig);
    m_db.setSetting("software.report.ts", StoredValues::timeText(now));
    queueRecord(json);
}

} // namespace updraft::agent
