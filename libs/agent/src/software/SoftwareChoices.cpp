#include "SoftwareChoices.h"

#include "ProductList.h"
#include "SoftwareContext.h"
#include "updraft/agent/Chosen.h"
#include "updraft/agent_install/OwnParts.h"
#include "updraft/base/Fs.h"
#include "updraft/model/Catalog.h"
#include "updraft/model/Grant.h"

#include <algorithm>
#include <filesystem>

namespace updraft::agent
{

using base::Json;
using base::Version;

// Names, and where releases come from, may have changed in the catalogue.
void SoftwareChoices::refresh()
{
    for (const Chosen::Entry* e : m_context.chosen->all())
    {
        const Catalog::Package* package = m_context.catalogue->find(e->id);
        const auto grant = package ? m_context.catalogue->grant(e->id, m_context.voice.now()) : std::nullopt;
        const bool system = !e->product.package.empty();

        if (!grant || system != (grant->kind == Grant::Kind::System))
        {
            continue;
        }

        const std::string name = grant->systemName(m_products.manager());
        if (!system || !name.empty())
        {
            m_context.chosen->add(*package, *grant, e->by, name, m_context.voice.now());
        }
    }
}

void SoftwareChoices::failed(const std::string& product, const std::string& kind)
{
    if (m_context.catalogue->find(product) || m_context.chosen->find(product))
    {
        m_failed[product] = kind;
    }
}

std::string SoftwareChoices::refusal(const std::string& product) const
{
    if (!m_context.catalogue->find(product))
    {
        return "no-product";
    }

    const auto grant = m_context.catalogue->grant(product, m_context.voice.now());

    if (!grant)
    {
        return "not-granted";
    }

    if (product == OwnParts::kConsole && !m_products.consoleLacks().empty())
    {
        return m_products.consoleLacks();
    }

    return grant->kind == Grant::Kind::System ? "system-package" : "";
}

std::string SoftwareChoices::choose(const std::string& product, Chosen::By by)
{
    if (const std::string why = refusal(product); !why.empty())
    {
        return why;
    }

    m_context.chosen->add(*m_context.catalogue->find(product),
                          *m_context.catalogue->grant(product, m_context.voice.now()), by, {}, m_context.voice.now());
    m_context.voice.record("info", product,
                           by == Chosen::By::Fleet ? "chosen for this machine by an approved command"
                                                   : "chosen by somebody at this machine");

    if (OwnParts::find(product))
    {
        m_products.refreshParts(); // where it goes
    }

    return {};
}

// After a restart: what was only about to be installed when the agent stopped.
void SoftwareChoices::dropUnfinished()
{
    for (const Chosen::Entry* e : m_context.chosen->all())
    {
        if (m_products.installed(e->id).empty() && m_context.releases->pending(e->id).empty())
        {
            m_context.chosen->forget(e->id);
        }
    }

    // an application that was removed for good, when only the clearing up is missing
    std::error_code ec;
    for (std::filesystem::directory_iterator it(base::Fs::path(m_context.config.stateDir + "/applications"), ec), end;
         !ec && it != end; it.increment(ec))
    {
        if (m_context.installs->vendors().record(base::Fs::utf8(it->path().filename())).size() == 0)
        {
            base::Fs::removeTree(base::Fs::utf8(it->path()) + "/removed");
        }
    }
}

// The first install of something chosen did not work out: it is offered again, not tried again and again.
void SoftwareChoices::forgetFailed(const std::string& product)
{
    if (m_context.chosen->find(product) && m_products.installed(product).empty() &&
        m_context.releases->pending(product).empty() && !m_context.installs->has(product))
    {
        m_context.chosen->forget(product);
    }
}

std::string SoftwareChoices::failure(const std::string& product) const
{
    const auto it = m_failed.find(product);

    return it == m_failed.end() ? std::string() : it->second;
}

} // namespace updraft::agent
