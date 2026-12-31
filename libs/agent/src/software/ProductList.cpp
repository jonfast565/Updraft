#include "ProductList.h"

#include "SoftwareContext.h"
#include "updraft/agent/Chosen.h"
#include "updraft/agent/ConsoleNeeds.h"
#include "updraft/agent_config/ProductConfig.h"
#include "updraft/agent_install/OwnPackage.h"
#include "updraft/agent_install/OwnParts.h"
#include "updraft/agent_install/OwnUpdate.h"
#include "updraft/agent_run/ExternalResult.h"
#include "updraft/agent_run/OpenPrograms.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Process.h"
#include "updraft/github/RepoRef.h"
#include "updraft/model/Grant.h"
#include "updraft/state/ProductRecord.h"

#include <algorithm>
#include <filesystem>

namespace updraft::agent
{

using base::Json;
using base::Version;

bool ProductList::managed(const std::string& name) const
{
    const auto named = [&](const ProductConfig& p)
    {
        return p.name == name;
    };

    return name == OwnUpdate::kId || std::ranges::any_of(m_context.config.products, named) ||
           std::ranges::any_of(m_context.config.packageProducts, named);
}

std::vector<ProductConfig> ProductList::all() const
{
    std::vector<ProductConfig> all = m_context.config.products;

    if (m_own)
    {
        all.push_back(*m_own);
    }

    for (const auto& [id, part] : m_parts)
    {
        all.push_back(part);
    }

    for (const Chosen::Entry* e : m_context.chosen->all())
    {
        if (e->product.package.empty() && !managed(e->id) && !m_parts.contains(e->id))
        {
            all.push_back(e->product);
        }
    }

    return all;
}

std::vector<ProductConfig> ProductList::ofSystem() const
{
    std::vector<ProductConfig> all = m_context.config.packageProducts;

    for (const Chosen::Entry* e : m_context.chosen->all())
    {
        if (!e->product.package.empty() && !managed(e->id) && m_context.catalogue->grant(e->id, m_context.voice.now()))
        {
            all.push_back(e->product);
        }
    }

    return all;
}

std::vector<std::string> ProductList::names() const
{
    std::vector<std::string> names;

    for (const ProductConfig& p : all())
    {
        names.push_back(p.name);
    }

    return names;
}

std::string ProductList::manager() const
{
    return m_context.runner() && m_context.runner()->manager() ? m_context.runner()->manager()->name() : std::string();
}

void ProductList::refresh()
{
    refreshParts();

    const auto grant = m_context.catalogue->grant(OwnUpdate::kId, m_context.voice.now());
    const std::string why = grant ? OwnUpdate::refusalText(OwnUpdate::refusal(m_context.config)) : std::string();

    if (!why.empty() && why != m_ownSaid)
    {
        m_context.voice.log("warn", OwnUpdate::kId, why);
    }

    m_ownSaid = why;
    m_own = OwnUpdate::product(m_context.config, grant);

    if (!m_own || m_context.selfUpdate->holding())
    {
        return;
    }

    noteOwnVersion();

    const std::string bad = m_context.db.setting(std::string("self.bad.") + OwnUpdate::kId);
    if (!bad.empty())
    {
        m_context.installs->noteFailure(OwnUpdate::kId, bad); // it was put back once: not tried again by itself
    }
}

// What is installed is this program. Only a change of it counts: a package that holds another version than its label
// says would otherwise be installed again and again.
void ProductList::noteOwnVersion()
{
    constexpr const char* kLast = "self.running";
    const std::string now = OwnUpdate::running().toString();
    ProductRecord rec = m_context.db.product(OwnUpdate::kId).value_or(ProductRecord{});

    if (!rec.installedVersion.empty() && m_context.db.setting(kLast) == now)
    {
        return;
    }

    m_context.db.setSetting(kLast, now);

    if (rec.installedVersion == now)
    {
        return;
    }

    rec.name = OwnUpdate::kId;
    rec.installedVersion = now;
    rec.previousVersion.clear();
    rec.installDir = m_own->installDir;
    m_context.db.upsertProduct(rec);
}

// One that is here is kept up to date once it is granted; one that isn't comes only when somebody chooses or assigns
// it.
void ProductList::refreshParts()
{
    m_parts.clear();

    for (const OwnParts::Part& part : OwnParts::all())
    {
        const std::string id = part.id;
        const auto grant = managed(id) ? std::nullopt : m_context.catalogue->grant(id, m_context.voice.now());
        const auto place = OwnParts::place(part, m_context.config);
        const Chosen::Entry* chosen = m_context.chosen->find(id);

        if (!grant || grant->kind != Grant::Kind::Release || !place || place->msi)
        {
            continue; // a newer .msi updates that one
        }

        if (!chosen && !(m_context.config.ownUpdate.enabled && place->here()))
        {
            continue;
        }

        ProductConfig config = chosen ? chosen->product : ProductConfig{};
        config.name = id;
        config.repo = RepoRef::parse(grant->repo);
        config.installDir = place->dir;

        m_parts[id] = std::move(config);

        if (const std::string bad = m_context.db.setting("self.bad." + id); !bad.empty())
        {
            m_context.installs->noteFailure(id, bad);
        }

        if (!m_context.installs->has(id))
        {
            notePart(id, place->dir, place->version);
        }
    }
}

// As noteOwnVersion(): somebody may have put another version there, but only a change of what is there counts.
void ProductList::notePart(const std::string& id, const std::string& dir, const std::string& version)
{
    const std::string key = "part.seen." + id;

    if (version.empty() || m_context.db.setting(key) == version)
    {
        return;
    }

    m_context.db.setSetting(key, version);

    ProductRecord rec = m_context.db.product(id).value_or(ProductRecord{});

    if (rec.installedVersion == version)
    {
        return;
    }

    rec.name = id;
    rec.installedVersion = version;
    rec.previousVersion.clear();
    rec.installDir = dir;
    m_context.db.upsertProduct(rec);
}

std::string ProductList::platformFor(const std::string& product) const
{
    return product == OwnUpdate::kId && m_own ? OwnPackage::platform(m_context.config) : m_context.config.platform;
}

std::optional<ExternalResult> ProductList::openProgram(const std::string& product) const
{
    if (product == OwnUpdate::kId && m_own && OwnPackage::isIt(m_context.config))
    {
        return openOwnProgram();
    }

    const OwnParts::Part* part = OwnParts::find(product);
    const auto place = part && part->closedFirst ? OwnParts::place(*part, m_context.config) : std::nullopt;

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
std::optional<ExternalResult> ProductList::openOwnProgram() const
{
    for (const std::string& folder : OwnPackage::folders(m_context.config))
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

std::string ProductList::installed(const std::string& id) const
{
    if (const Chosen::Entry* entry = m_context.chosen->find(id); entry && !entry->product.package.empty())
    {
        return entry->systemVersion;
    }

    if (const auto it = m_seen.find(id); it != m_seen.end())
    {
        return it->second;
    }

    const auto rec = m_context.db.product(id);

    return rec ? rec->installedVersion : std::string();
}

// The package that brought this agent on Windows holds Updraft Fleet, too.
bool ProductList::isInOwnPackage(const std::string& product) const
{
    if (product != OwnParts::kConsole || !OwnPackage::isIt(m_context.config))
    {
        return false;
    }

    const auto place = OwnParts::place(*OwnParts::find(product), m_context.config);

    return place && !place->here();
}

// Asked again with each check: somebody may have installed a desktop or updated the system.
const std::string& ProductList::consoleLacks() const
{
    if (!m_consoleLacks)
    {
        m_consoleLacks = ConsoleNeeds::lacks(ConsoleNeeds::look(m_context.config.platform, m_context.config.system));
    }

    return *m_consoleLacks;
}

const ProductConfig* ProductList::find(const std::string& name) const
{
    for (const ProductConfig& p : m_context.config.products)
    {
        if (p.name == name)
        {
            return &p;
        }
    }

    if (m_own && m_own->name == name)
    {
        return &*m_own;
    }

    if (const auto part = m_parts.find(name); part != m_parts.end())
    {
        return &part->second;
    }

    const Chosen::Entry* entry = m_context.chosen->find(name);

    return entry && entry->product.package.empty() ? &entry->product : nullptr;
}

} // namespace updraft::agent
