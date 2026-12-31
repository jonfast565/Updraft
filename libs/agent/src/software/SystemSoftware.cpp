#include "SystemSoftware.h"

#include "ProductList.h"
#include "SoftwareChoices.h"
#include "SoftwareContext.h"
#include "updraft/agent/Chosen.h"
#include "updraft/agent_config/ProductConfig.h"
#include "updraft/agent_work/PackageJob.h"
#include "updraft/agent_work/PackageProducts.h"
#include "updraft/agent_work/PackageRunner.h"
#include "updraft/model/Grant.h"
#include "updraft/model/PackageTarget.h"
#include "updraft/rule_lang/Packages.h"

#include <algorithm>
#include <filesystem>

namespace updraft::agent
{

using base::Json;
using base::Version;

// The last version of a system package that was here: an older one after its removal is going back, too.
void SystemSoftware::remember(const std::string& product, const std::string& version)
{
    const std::string key = PackageProducts::hadKey(product);
    if (!version.empty() && version != "unknown" && m_context.db.setting(key) != version)
    {
        m_context.db.setSetting(key, version);
    }
}

void SystemSoftware::rememberAll(const PackageJob::Result& result)
{
    const auto names = m_context.catalogue->systemNames(m_products.manager(), m_context.voice.now());
    for (const auto* versions : { &result.before, &result.versions })
    {
        for (const auto& [package, version] : *versions)
        {
            rememberPackage(package, version, names);
        }
    }
}

// names: package -> the product it is in the catalogue.
void SystemSoftware::rememberPackage(const std::string& package, const std::string& version,
                                     const std::map<std::string, std::string>& names)
{
    if (const auto it = names.find(package); it != names.end())
    {
        remember(it->second, version);
    }

    for (const ProductConfig& product : m_products.ofSystem())
    {
        if (product.package == package)
        {
            remember(product.name, version);
        }
    }
}

// What a package manager says is installed. Something a person here chose and took off again by hand stays off.
bool SystemSoftware::installed(const std::string& product, const std::string& version)
{
    remember(product, version);

    std::string& known = m_products.seen(product);
    const Chosen::Entry* entry = m_context.chosen->find(product);
    const std::string before = known.empty() && entry ? entry->systemVersion : known;
    known = version;

    if (!entry || before == version)
    {
        return true;
    }

    if (version.empty() && entry->by == Chosen::By::Person)
    {
        m_context.voice.record("info", product, "it was removed on this machine: no longer kept up to date");
        m_context.chosen->forget(product);
        m_context.changed();
        return false;
    }

    m_context.chosen->setSystemVersion(product, version);
    m_context.changed();
    return true;
}

// A signed packages command changed something the catalogue has: from now on it is one of this machine's packages, or
// no longer.
void SystemSoftware::changed(const fleet::Packages& p, const PackageJob::Result& r)
{
    rememberAll(r);

    if (r.outcome != "applied" || (p.op != fleet::Packages::Op::Install && p.op != fleet::Packages::Op::Remove))
    {
        return;
    }

    const auto names = m_context.catalogue->systemNames(m_products.manager(), m_context.voice.now());
    for (const auto& ref : p.packages)
    {
        const auto it = names.find(ref.name);

        if (it == names.end() || m_products.managed(it->second))
        {
            continue;
        }

        const std::string& id = it->second;

        m_products.forgetSeen(id);

        if (p.op == fleet::Packages::Op::Remove)
        {
            m_context.chosen->forget(id);
            continue;
        }

        m_context.chosen->add(*m_context.catalogue->find(id), *m_context.catalogue->grant(id, m_context.voice.now()),
                              Chosen::By::Fleet, ref.name, m_context.voice.now());

        if (const auto found = r.versions.find(ref.name); found != r.versions.end())
        {
            installed(id, found->second);
        }
    }

    m_context.changed();
}

std::string SystemSoftware::refusal(const Grant& g) const
{
    if (!m_context.packages || !m_context.packages->products())
    {
        return "packages-off";
    }

    const std::string name = g.systemName(m_products.manager());

    return name.empty() ? "other-platform"
                        : m_context.runner()->refusal({ fleet::Packages::Op::Install, { { name, {} } } });
}

std::string SystemSoftware::install(const Chosen::Entry& e, const PackageTarget& target)
{
    auto onInstalled = [this, id = e.id](const PackageJob::Result& r)
    {
        if (r.outcome != "applied")
        {
            m_choices.forgetFailed(id);
            m_choices.failed(id, "install");
        }

        m_context.changed();

        if (!m_context.host.busy())
        {
            m_context.voice.idle();
        }
    };

    return m_context.packages->products()->installNow(e.product, target, m_context.voice.now(), std::move(onInstalled));
}

void SystemSoftware::remove(const std::string& product, const std::string& command)
{
    PackageRunner::Extras extras;
    extras.ownYes = true; // whatever became of its grant: it goes

    const fleet::Packages packages
    {
        fleet::Packages::Op::Remove,
        { { m_context.chosen->find(product)->product.package, {} } }
    };

    auto done = [this, product, command](const PackageJob::Result& r)
    {
        const bool ok = r.outcome == "applied";

        rememberAll(r);

        if (ok)
        {
            m_context.chosen->forget(product);
            m_products.forgetSeen(product);
        }
        else
        {
            m_choices.failed(product, "remove");
        }

        m_context.voice.record(ok ? "info" : "warn", product,
                               ok ? "removed"
                                  : "not removed: " + r.code + (r.detail.empty() ? "" : " (" + r.detail + ")"));

        if (!command.empty())
        {
            m_context.packages->report(command, r);
        }

        m_context.changed();

        if (!m_context.host.busy())
        {
            m_context.voice.idle();
        }
    };

    m_context.runner()->submit(product, packages, extras, std::move(done));
    m_context.changed();
}

} // namespace updraft::agent
