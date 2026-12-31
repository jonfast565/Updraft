#include "updraft/agent/SoftwarePortal.h"

#include "ProductList.h"
#include "SoftwareChoices.h"
#include "SoftwareContext.h"
#include "SystemSoftware.h"
#include "updraft/agent/Chosen.h"
#include "updraft/agent/SoftwareIcons.h"
#include "updraft/agent/SoftwareOffers.h"
#include "updraft/agent_install/InstallSpec.h"
#include "updraft/agent_install/OwnUpdate.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/Json.h"
#include "updraft/base/Text.h"
#include "updraft/machine_care/StoredValues.h"
#include "updraft/model/Catalog.h"
#include "updraft/model/Grant.h"
#include "updraft/model/SoftwareOffer.h"

#include <algorithm>
#include <filesystem>

namespace updraft::agent
{

using base::Json;
using base::Version;

namespace
{

constexpr std::size_t kPageBytes = 400 * 1024; // well below what one line on the socket may have

} // namespace

Json SoftwarePortal::textList(const std::vector<std::string>& v)
{
    Json out = Json::Array{};

    for (const std::string& s : v)
    {
        out.push(s);
    }

    return out;
}

Json SoftwarePortal::categoriesOf(const Catalog& c)
{
    Json out = Json::Array{};

    for (const Catalog::Category& k : c.categories)
    {
        out.push(Json().set("id", k.id).set("name", k.name).set("parent", k.parent));
    }

    return out;
}

Json SoftwarePortal::collectionsOf(const Catalog& c)
{
    Json out = Json::Array{};

    for (const Catalog::Collection& k : c.collections)
    {
        out.push(
            Json().set("id", k.id).set("name", k.name).set("summary", k.summary).set("packages", textList(k.packages)));
    }

    return out;
}

void SoftwarePortal::addShown(const Catalog& catalog, const SoftwareOffers::Here& machine,
                              std::vector<std::string>* ids) const
{
    for (const Catalog::Package& package : catalog.packages)
    {
        if (package.id == OwnUpdate::kId)
        {
            continue; // it keeps itself up to date: nothing to choose here
        }

        const auto grant = m_context.catalogue->grant(package.id, m_context.voice.now());
        const bool here = grant &&
                          (grant->kind == Grant::Kind::Release || !grant->systemName(machine.manager).empty()) &&
                          package.runsOn(m_context.config.platform);
        if (m_context.chosen->find(package.id) || (package.listed && package.isFor(m_context.config.audiences()) &&
                                                   (here || !m_products.installed(package.id).empty())))
        {
            ids->push_back(package.id);
        }
    }
}

// Somebody looking for software sees what could ever be installed here, and everything that is.
std::vector<std::string> SoftwarePortal::shown(const SoftwareOffers::Here& machine) const
{
    std::vector<std::string> ids;

    if (const Catalog* catalog = m_context.catalogue->current())
    {
        addShown(*catalog, machine, &ids);
    }

    for (const Chosen::Entry* entry : m_context.chosen->all())
    {
        if (!m_context.catalogue->find(entry->id))
        {
            ids.push_back(entry->id);
        }
    }

    return ids;
}

Json SoftwarePortal::summary(const std::string& id, const SoftwareOffers::Here& h) const
{
    const SoftwareOffers::Offer offer = m_offers.offer(id, h);
    const Catalog::Package* package = m_context.catalogue->find(id);
    const Chosen::Entry* mine = m_context.chosen->find(id);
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

    if (const std::string failed = m_choices.failure(id); !failed.empty())
    {
        json.set("failed", failed);
    }

    if (m_offers.askedLately(id) && m_context.settings->denied(id))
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

Json SoftwarePortal::list(std::size_t offset) const
{
    const SoftwareOffers::Here currentHere = m_offers.here();
    const std::vector<std::string> ids = shown(currentHere);
    Json packages = Json::Array{};
    std::size_t bytes = 0;
    std::size_t at = std::min(offset, ids.size());

    for (; at < ids.size() && bytes < kPageBytes; ++at)
    {
        const Json one = summary(ids[at], currentHere);

        bytes += one.dump().size();
        packages.push(one);
    }

    Json json;

    json.set("enabled", m_context.config.portal.enabled)
        .set("serial", double(m_context.catalogue->serial()))
        .set("total", double(ids.size()))
        .set("packages", std::move(packages));

    if (at < ids.size())
    {
        json.set("next", double(at));
    }

    const Catalog* catalog = m_context.catalogue->current();

    if (offset > 0 || !catalog)
    {
        return json;
    }

    json.set("categories", categoriesOf(*catalog)).set("collections", collectionsOf(*catalog));

    if (catalog->expired(m_context.voice.now()))
    {
        json.set("expired", true);
    }

    return json;
}

Json SoftwarePortal::package(const std::string& id) const
{
    const SoftwareOffers::Here currentHere = m_offers.here();

    const std::vector<std::string> shown = this->shown(currentHere);
    if (std::ranges::find(shown, id) == shown.end())
    {
        return {};
    }

    Json summary = this->summary(id, currentHere);

    if (const Catalog::Package* package = m_context.catalogue->find(id))
    {
        summary.set("description", package->description).set("homepage", package->homepage);
    }

    if (const Chosen::Entry* mine = m_context.chosen->find(id))
    {
        summary.set("by", Chosen::byName(mine->by)).set("since", StoredValues::timeText(mine->since));
    }

    if (const auto grant = m_context.catalogue->grant(id, m_context.voice.now()); grant && grant->vendor)
    {
        summary.set("licenses", textList(grant->vendor->licenses));
    }

    return summary;
}

Json SoftwarePortal::icon(const std::string& icon)
{
    if (!m_context.catalogue->icons().contains(icon))
    {
        return {};
    }

    const SoftwareIcons::Answer answer = m_context.icons->get(icon, m_context.voice.now());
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

std::string SoftwarePortal::install(const std::string& id)
{
    const SoftwareOffers::Here currentHere = m_offers.here();
    const SoftwareOffers::Offer offer = m_offers.offer(id, currentHere);

    if (!offer.install.empty())
    {
        return offer.install;
    }

    m_choices.worked(id);

    if (!offer.system)
    {
        std::string why;

        if (m_context.host.install(Chosen::By::Person, id, offer.version, &why))
        {
            return {};
        }

        m_context.voice.record("warn", id, "not installed: " + why);
        return "failed";
    }

    const auto grant = m_context.catalogue->grant(id, m_context.voice.now());
    const Chosen::Entry* entry = m_context.chosen->add(*m_context.catalogue->find(id), *grant, Chosen::By::Person,
                                                       grant->systemName(currentHere.manager), m_context.voice.now());

    m_context.voice.record("info", id, "chosen by somebody at this machine");

    const std::string why = m_system.install(*entry, { offer.version, {} });

    if (!why.empty())
    {
        m_choices.forgetFailed(id);
        m_choices.failed(id, "install");
    }

    m_context.changed();
    return why;
}

std::string SoftwarePortal::request(const std::string& id, const std::string& note)
{
    const std::string text = base::Text::trimmed(note);

    if (!SoftwareOffer::validNote(text))
    {
        return "note";
    }

    if (const std::string why = m_offers.offer(id, m_offers.here()).request; !why.empty())
    {
        return why;
    }

    Json json = Json().set("type", "software_request").set("machine", m_context.host.machine()).set("package", id);

    if (!text.empty())
    {
        json.set("note", text);
    }

    m_context.host.send(json);

    const auto before = Json::parse(m_context.db.setting(SoftwareOffers::kAsked));
    Json asked = before && before->isObject() ? *before : Json();

    m_context.db.setSetting(SoftwareOffers::kAsked,
                            asked.set(id, StoredValues::timeText(m_context.voice.now())).dump());
    m_context.voice.record("info", id, "somebody at this machine asked for it");
    m_context.changed();
    return {};
}

std::string SoftwarePortal::remove(const std::string& id)
{
    if (const std::string why = m_offers.removeRefusal(id, true); !why.empty())
    {
        return why;
    }

    return uninstall(id, {}, nullptr);
}

std::string SoftwarePortal::uninstall(const std::string& product, const std::string& command, bool* later)
{
    if (const std::string why = m_offers.removeRefusal(product, false); !why.empty())
    {
        return why;
    }

    m_choices.worked(product);

    const Chosen::Entry* entry = m_context.chosen->find(product);
    if (entry && !entry->product.package.empty())
    {
        if (later)
        {
            *later = true;
        }

        m_system.remove(product, command);
        return {};
    }

    std::string why;

    InstallSpec spec;
    spec.product = product;
    spec.version = m_products.installed(product);
    spec.kind = "uninstall";
    spec.logId = command;

    if (m_context.host.enqueue(spec, &why))
    {
        return {};
    }

    m_context.voice.record("warn", product, "not removed: " + why);
    return "failed";
}

} // namespace updraft::agent
