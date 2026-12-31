#include "InstallOrders.h"

#include "software/ProductList.h"
#include "software/SoftwareChoices.h"
#include "updraft/agent/PolicyDesk.h"
#include "updraft/agent/ReleaseDesk.h"
#include "updraft/agent_config/AgentConfig.h"
#include "updraft/agent_install/InstallDesk.h"
#include "updraft/base/Version.h"
#include "updraft/state/StateDb.h"

namespace updraft::agent
{

namespace
{

using Version = base::Version;

}

bool InstallOrders::take(Chosen::By by, const std::string& product, const std::string& version, std::string* err,
                         const std::string& command)
{
    const auto rec = m_db.product(product);
    const auto target = Version::parse(version);

    if (!target)
    {
        if (err)
        {
            *err = "'" + version + "' is not a valid version";
        }

        return false;
    }

    if (const std::string why = m_installs->check().recalled(product, *target); !why.empty())
    {
        if (err)
        {
            *err = why;
        }

        return false;
    }

    if (m_installs->removing(product))
    {
        if (err)
        {
            *err = product + " is being removed";
        }

        return false;
    }

    if (const std::string why = m_products.find(product) ? std::string() : m_choices.choose(product, by); !why.empty())
    {
        if (err)
        {
            *err = why == "no-product" ? "unknown product '" + product + "'" : product + " cannot be installed: " + why;
        }

        return false;
    }

    m_installs->forgetFailure(product); // an explicit request overrides the failure back-off
    m_db.setSetting("self.bad." + product, {});

    std::string kind = "install";

    if (rec && !rec->installedVersion.empty())
    {
        const auto cur = Version::parse(rec->installedVersion);

        kind = cur && *target < *cur ? "rollback" : "update";
    }

    InstallSpec spec;
    spec.product = product;
    spec.version = target->toString();
    spec.kind = kind;
    spec.logId = command;

    return m_installs->enqueue(spec, err);
}

bool InstallOrders::stillWanted(const InstallSpec& spec) const
{
    if (!spec.undoes.empty())
    {
        return m_products.installed(spec.product) == spec.undoes;
    }

    if (!spec.automatic || !spec.prestage.empty() || spec.kind == "uninstall")
    {
        return true; // what is fetched ahead isn't installed yet
    }

    const auto policy = m_policy->stored();
    const ProductConfig* pc = m_products.find(spec.product);

    if (!policy || !pc)
    {
        return false;
    }

    return !m_releases->kindNow(*policy, *pc, spec.version).empty();
}

void InstallOrders::rememberFailures()
{
    for (const ProductConfig& configured : m_config.products)
    {
        const std::string bad = m_db.setting("self.bad." + configured.name);
        if (configured.self && !bad.empty())
        {
            m_installs->noteFailure(configured.name, bad); // an automatic self-rollback is not retried on its own
        }
    }
}

} // namespace updraft::agent
