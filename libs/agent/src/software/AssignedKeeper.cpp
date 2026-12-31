#include "AssignedKeeper.h"

#include "ProductList.h"
#include "SoftwareChoices.h"
#include "SoftwareContext.h"
#include "SystemSoftware.h"
#include "updraft/agent/Chosen.h"
#include "updraft/agent/SoftwareOffers.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/Json.h"
#include "updraft/base/Time.h"
#include "updraft/machine_care/StoredValues.h"
#include "updraft/model/AssignedRecord.h"
#include "updraft/model/AssignedSoftware.h"

#include <algorithm>
#include <filesystem>

namespace updraft::agent
{

using base::Json;
using base::Version;

namespace
{

constexpr const char* kAssigned = "portal.assigned"; // AssignedRecord

} // namespace

AssignedRecord AssignedKeeper::record() const
{
    return AssignedRecord::parse(m_context.db.setting(kAssigned));
}

std::string AssignedKeeper::why(const std::string& id, const AssignedSoftware::Item& item,
                                const SoftwareOffers::Here& h) const
{
    if (const std::string why = record().why(id, item); !why.empty())
    {
        return why;
    }

    const std::string why = m_offers.offer(id, h).assign;

    if (why == "working")
    {
        return {};
    }

    return why.empty() && !m_context.host.deferralReason().empty() ? "held" : why;
}

// As a signed install would, but it obeys whatever holds an automatic one: the window, a pause, the publisher's dates.
void AssignedKeeper::follow()
{
    const auto items = m_context.settings->assigned();
    AssignedRecord record = this->record();
    const std::string before = record.dump();

    record.keepOnly(items);

    const SoftwareOffers::Here currentHere = items.empty() ? SoftwareOffers::Here{} : m_offers.here();
    const bool held = !m_context.host.deferralReason().empty();

    const auto save = [&]
    {
        if (record.dump() != m_context.db.setting(kAssigned))
        {
            m_context.db.setSetting(kAssigned, record.dump());
        }
    };

    for (const auto& [id, item] : items)
    {
        if (!m_products.installed(id).empty())
        {
            record.here(id, item);
            keep(id);
            continue;
        }

        const bool due =
            !held && m_context.releases->pending(id).empty() && record.due(id, item, m_context.voice.now());
        const SoftwareOffers::Offer offer = due ? m_offers.offer(id, currentHere) : SoftwareOffers::Offer{};

        if (!due || !offer.assign.empty())
        {
            continue;
        }

        record.trying(id, item, m_context.voice.now());
        save(); // first: an installer that takes the machine down counts too
        put(id, offer);
    }

    save();

    if (!items.empty() || record.dump() != before)
    {
        report();
    }
}

void AssignedKeeper::keep(const std::string& id)
{
    const Chosen::Entry* entry = m_context.chosen->find(id);
    const auto grant = m_context.catalogue->grant(id, m_context.voice.now());

    if (m_products.managed(id) || !grant || (entry && entry->by == Chosen::By::Fleet))
    {
        return;
    }

    m_context.chosen->add(*m_context.catalogue->find(id), *grant, Chosen::By::Fleet,
                          grant->systemName(m_products.manager()), m_context.voice.now());
}

void AssignedKeeper::put(const std::string& id, const SoftwareOffers::Offer& offer)
{
    m_context.voice.record("info", id, "the fleet puts it on this machine");
    m_choices.worked(id);

    std::string why;

    if (!offer.system)
    {
        if (!m_context.host.install(Chosen::By::Fleet, id, offer.version, &why))
        {
            m_context.voice.log("warn", id, "not installed: " + why);
        }

        return;
    }

    const auto grant = m_context.catalogue->grant(id, m_context.voice.now());
    const Chosen::Entry* entry = m_context.chosen->add(*m_context.catalogue->find(id), *grant, Chosen::By::Fleet,
                                                       grant->systemName(m_products.manager()), m_context.voice.now());
    if (why = m_system.install(*entry, { offer.version, {} }); !why.empty())
    {
        m_choices.forgetFailed(id);
        m_choices.failed(id, "install");
    }
}

// What was chosen here and which catalogue this machine has, when that changed and once a day.
void AssignedKeeper::report()
{
    if (m_context.config.report.url.empty() || !m_context.config.report.software)
    {
        return;
    }

    Json packages = Json::Array{};

    for (const Chosen::Entry* e : m_context.chosen->all())
    {
        if (const std::string installed = m_products.installed(e->id); !installed.empty())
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
                    .set("machine", m_context.host.machine())
                    .set("catalog", double(m_context.catalogue->serial()))
                    .set("manager", m_products.manager())
                    .set("packages", std::move(packages));
    Json missing = Json::Object{};

    const auto items = m_context.settings->assigned();
    const SoftwareOffers::Here currentHere = items.empty() ? SoftwareOffers::Here{} : m_offers.here();
    for (const auto& [id, item] : items)
    {
        if (m_products.installed(id).empty())
        {
            missing.set(id, Json().set("number", item.number).set("why", why(id, item, currentHere)));
        }
    }

    if (missing.size() > 0)
    {
        json.set("missing", std::move(missing));
    }

    const std::string sig = base::Crypto::sha256Hex(m_context.config.report.url + json.dump());
    const base::TimePoint now = base::Time::now();

    const auto last = StoredValues::time(m_context.db.setting("software.report.ts"));
    if (sig == m_context.db.setting("software.report.sig") && last && now - *last < std::chrono::hours(24))
    {
        return;
    }

    m_context.db.setSetting("software.report.sig", sig);
    m_context.db.setSetting("software.report.ts", StoredValues::timeText(now));
    m_context.host.send(json);
}

} // namespace updraft::agent
