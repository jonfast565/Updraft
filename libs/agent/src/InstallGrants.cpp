#include "InstallGrants.h"

#include "Lookup.h"
#include "updraft/agent/Catalogue.h"
#include "updraft/agent/Voice.h"

#include "software/ProductList.h"
#include "updraft/agent_config/ProductConfig.h"
#include "updraft/base/Url.h"
#include "updraft/model/Artifact.h"
#include "updraft/model/InstallPermit.h"

#include <algorithm>

namespace updraft::agent
{

// "" = this release may go on. A person signed that in the package's grant: a manifest alone never makes the agent run
// a vendor's code, unless external_installers.without_grant says so for agent.json's products. Those need no grant for
// an Updraft package, and going back to one that was here before is always possible.
std::string InstallGrants::refusal(const std::string& product, const Artifact& art, bool rollback) const
{
    const ProductConfig* pc = m_products.find(product);
    if (art.external() && pc && pc->self)
    {
        return "the updater cannot update itself with a vendor installer";
    }

    const auto no = InstallPermit::refusal(facts(product, art, rollback));

    return no ? product + ": " + no->why : std::string();
}

InstallPermit::Facts InstallGrants::facts(const std::string& product, const Artifact& art, bool rollback) const
{
    InstallPermit::Facts out
    {
        art,
        m_config.externalInstallers.enabled,
        !m_products.managed(product) && !rollback,
        {},
        {},
        Lookup::value(m_acceptedLicenses, product),
        {}
    };

    out.grant = m_catalogue->grant(product, m_voice.now(), &out.missing);
    out.optional = m_config.externalInstallers.withoutGrant && m_products.managed(product);
    out.withdrawn = out.optional && m_catalogue->withdrawn(product, m_voice.now());

    // ASCII on both sides: the manifest's URL is ASCII, and the hosts list keeps an international name as "xn--..."
    if (const auto url = base::Url::parse(art.url))
    {
        out.server = url->host();
    }

    return out;
}

void InstallGrants::accept(const std::string& product, const std::string& licence)
{
    if (!m_acceptedLicenses[product].insert(licence).second)
    {
        return;
    }

    m_voice.record("info", product, ("licence \"" + licence + "\" accepted by an approved command"));
}

} // namespace updraft::agent
