#include "SoftwareRemoval.h"

#include "updraft/base/Json.h"
#include "updraft/base/Result.h"
#include "updraft/base/Time.h"
#include "updraft/fleet/Removed.h"
#include "updraft/legacy/Attempt.h"
#include "updraft/legacy/Setup.h"
#include "updraft/stuffit/Charset.h"

#include <algorithm>
#include <utility>

namespace updraft::legacy
{

using base::Json;
using base::Version;

SoftwareRemoval::SoftwareRemoval(Common& common, OfferFinder& offerFinder, Installs& installs)
    : m_common(common),
      m_offerFinder(offerFinder),
      m_installs(installs)
{}

void SoftwareRemoval::delist(const std::string& id)
{
    const auto matches = [&](const Product& p)
    {
        return p.chosen && p.name == id;
    };

    std::erase_if(m_common.config.products, matches);
    m_common.offers.erase(id);
}

// What is known without the network: the package's own record, or what its manifest said when it was installed.
std::string SoftwareRemoval::removalRefusal(const std::string& id, const ProductState& p) const
{
    if (p.installer.empty())
    {
        return Setup(m_common.host, m_common.folder).has(id) ? "" : "by-hand";
    }

    const auto spec = installerOf(p);

    return spec && m_offerFinder.uninstallerRefusal(*spec).empty() ? "" : "by-hand";
}

std::optional<InstallerSpec> SoftwareRemoval::installerOf(const ProductState& p)
{
    const auto parsed = Json::parse(p.installer);

    return parsed ? InstallerSpec::fromJson(*parsed) : std::nullopt;
}

bool SoftwareRemoval::takeAway(const std::string& id, std::string* why)
{
    const Product* mine = m_common.config.product(id);
    Product product;
    product.name = id;

    if (mine)
    {
        product = *mine;
    }

    State next = m_common.state;
    next.products[id].removing = true;

    if (!m_common.save(std::move(next), why))
    {
        return false; // no record, nothing is touched
    }

    const ProductState state = m_common.state.products[id];

    m_common.host.working("Removing " + id + " " + state.installed->toString());

    if (!state.installer.empty())
    {
        *why = m_installs.runUninstaller(*installerOf(state), *state.installed);
    }
    else
    {
        Setup setup(m_common.host, m_common.folder);
        bool restart = false;
        *why = setup.remove(
            { id, state.installed->toString(), state.installed->toString(), "uninstall", m_common.config.applications },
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

bool SoftwareRemoval::removed(const Product& product, std::string* why)
{
    State next = m_common.state;
    const Version gone = next.products[product.name].installed.value_or(Version());

    if (next.products[product.name].installed)
    {
        next.had[product.name] = gone;
    }

    next.products.erase(product.name);
    next.chosen.erase(product.name);
    next.ended(product.name, { Attempt::Result::Removed, gone, m_common.host.now(), {} });
    tellRemoval(product, gone, true, &next);

    if (!m_common.save(std::move(next), why))
    {
        return false;
    }

    delist(product.name);
    return true;
}

bool SoftwareRemoval::notRemoved(const Product& product, const std::string& message, std::string* why)
{
    State next = m_common.state;
    ProductState& state = next.products[product.name];
    state.removing = false;

    state.last =
    {
        Attempt::Result::Failed, state.installed.value_or(Version()), m_common.host.now(),
        Charset::toUtf8(message, m_common.host.charset())
    };

    next.ended(product.name, state.last);
    tellRemoval(product, state.last.version, false, &next);
    return m_common.save(std::move(next), why);
}

void SoftwareRemoval::tellRemoval(const Product& product, const Version& version, bool ok, State* next) const
{
    if (!m_common.membership || !m_common.config.report.state)
    {
        return;
    }

    Json json = Json()
                    .set("machine", m_common.scopeId())
                    .set("platform", m_common.host.platform())
                    .set("agent", Common::version().toString())
                    .set("product", product.name)
                    .set("from", version.toString());

    json.set("version", version.toString())
        .set("channel", product.channel)
        .set("kind", "uninstall")
        .set("automatic", false);
    json.set("outcome", ok ? "succeeded" : "failed")
        .set("rollback", false)
        .set("ts", base::Time::toIso(m_common.host.now()));

    if (!ok)
    {
        json.set("error_code", "uninstall");
    }

    next->report(json.dump());
}

// The computer stopped while something was being removed. A package's own record says whether it is gone; a vendor's
// uninstaller leaves none.
void SoftwareRemoval::settleRemoval(const Product& product, const std::string& trouble)
{
    std::string why;
    const bool package = m_common.state.products[product.name].installer.empty();

    if (package && !Setup(m_common.host, m_common.folder).has(product.name))
    {
        removed(product, &why);
        return;
    }

    const std::string end = !package ? "it may be half removed" : trouble.empty() ? "it was put back" : trouble;

    notRemoved(product, "Removing it was interrupted: " + end, &why);
}

} // namespace updraft::legacy
