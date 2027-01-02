#include "Reports.h"

#include "updraft/legacy/Watch.h"
#include "updraft/model/AssignedRecord.h"
#include "updraft/model/Catalog.h"
#include "updraft/model/KeyFingerprint.h"

#include <cstdint>
#include <utility>

namespace updraft::legacy
{

using base::Json;

Reports::Reports(Common& common, OfferFinder& offerFinder, ChosenSoftware& chosenSoftware, OwnComputer& ownComputer)
    : m_common(common),
      m_offerFinder(offerFinder),
      m_chosenSoftware(chosenSoftware),
      m_ownComputer(ownComputer)
{}

std::string Reports::readyReason(const Product& product, const Offer& offer) const
{
    const std::string why = m_offerFinder.gate(product, offer).reason;

    return why.empty() ? "approval" : why; // it was tried before, skipped, or updates are paused: a person decides
}

// No names of people or files but with report.details, and the computer's own only with report.identify: as the agent's
// reports.
base::Json Reports::about() const
{
    using base::Json;
    Json all = Json::Array{};
    Json groups = Json::Array{};
    const std::string machine = m_common.scopeId();

    for (const std::string& group : m_common.config.hostGroups)
    {
        groups.push(group);
    }

    if (m_common.config.report.state)
    {
        all.push(trustReport());
    }

    Json products = productsReport();

    if (m_common.config.report.software)
    {
        all.push(softwareReport());
    }

    if (m_common.config.report.state)
    {
        all.push(stateReport(std::move(products), groups));
    }

    Json disks = Json().set("type", "disks").set("machine", machine); // without a report the server forgets what it had

    if (m_common.config.report.disks)
    {
        disks.set("report", m_ownComputer.disks().toJson());
    }

    all.push(std::move(disks));

    if (m_common.host.system())
    {
        // while something of it is kept, as the agent
        Json system = Json().set("type", "system").set("machine", machine);

        if (const auto how = Json::parse(m_common.state.system))
        {
            system.set("report", *how);
        }

        all.push(std::move(system));
    }

    if (const auto files = m_common.files ? m_common.files->report() : std::nullopt)
    {
        all.push(*files);
    }

    if (m_common.config.report.telemetry)
    {
        all.push(telemetryReport(groups));
    }

    return all;
}

base::Json Reports::trustReport() const
{
    using base::Json;
    Json trust = Json()
                     .set("type", "trust")
                     .set("machine", m_common.scopeId())
                     .set("root", KeyFingerprint::of(m_common.trust.root()))
                     .set("serial", m_common.trust.serial());

    if (m_common.state.policies.lastSerial() >= 0)
    {
        trust.set("policy", m_common.state.policies.lastSerial());
    }

    if (!m_common.trustRefused.empty())
    {
        trust.set("problem", "refused");
    }

    return trust;
}

base::Json Reports::productsReport() const
{
    using base::Json;
    Json products = Json::Array{};

    for (const Product& product : m_common.config.products)
    {
        const auto known = m_common.state.products.find(product.name);
        Json about = Json()
                         .set("product", product.name)
                         .set("channel", product.channel)
                         .set("install_mode", product.automatic ? "auto" : "ask")
                         .set("delivery", "vendor");

        about.set("installed", known != m_common.state.products.end() && known->second.installed
                                   ? known->second.installed->toString()
                                   : std::string());

        const auto offer = m_common.offers.find(product.name);
        const bool waits = offer != m_common.offers.end() && offer->second.kind == Offer::Kind::Waiting;
        if (offer != m_common.offers.end() && (waits || offer->second.kind == Offer::Kind::Ready))
        {
            about.set("ready", offer->second.version->toString())
                .set("ready_reason", waits                      ? "scheduled"
                                     : offer->second.attended() ? "attended"
                                                                : readyReason(product, offer->second));
        }

        products.push(std::move(about));
    }

    return products;
}

base::Json Reports::stateReport(base::Json products, const base::Json& groups) const
{
    using base::Json;
    Json state = Json()
                     .set("type", "state")
                     .set("machine", m_common.scopeId())
                     .set("platform", m_common.host.platform())
                     .set("agent", Common::version().toString())
                     .set("products", std::move(products))
                     .set("host_groups", groups);

    if (const std::string name = m_common.config.report.identify
                                     ? OwnComputer::reportedName(m_common.host.machineName(), m_common.host.charset())
                                     : std::string();
        !name.empty())
    {
        state.set("hostname", name);
    }

    if (m_common.config.report.details)
    {
        state.set("computer", m_ownComputer.details().toJson());
    }

    return state;
}

base::Json Reports::telemetryReport(const base::Json& groups) const
{
    using base::Json;
    Json facts = Json().set("agent.version", Common::version().toString()).set("agent.old_system", true);

    if (const std::string systemVersion = m_common.host.systemVersion(); !systemVersion.empty())
    {
        facts.set("os.version", systemVersion);
    }

    if (const std::string fell = m_common.fell(); !fell.empty())
    {
        facts.set("agent.fell", fell);
    }

    return Json()
        .set("type", "telemetry")
        .set("machine", m_common.scopeId())
        .set("platform", m_common.host.platform())
        .set("agent", Common::version().toString())
        .set("check_interval_minutes", Watch::kHour / 60)
        .set("facts", std::move(facts))
        .set("host_groups", groups);
}

Json Reports::softwareReport() const
{
    Json packages = Json::Array{};

    for (const auto& [id, choice] : m_common.state.chosen)
    {
        const auto it = m_common.state.products.find(id);
        if (it != m_common.state.products.end() && it->second.installed)
        {
            packages.push(Json()
                              .set("id", id)
                              .set("kind", "release")
                              .set("version", it->second.installed->toString())
                              .set("by", choice.fleet ? "fleet" : "person"));
        }
    }

    const Catalog* catalog = m_common.catalogue ? m_common.catalogue->current() : nullptr;
    Json json = Json()
                    .set("type", "software")
                    .set("machine", m_common.scopeId())
                    .set("catalog", catalog ? catalog->serial : std::int64_t(-1))
                    .set("manager", "")
                    .set("packages", std::move(packages));
    const AssignedRecord record = AssignedRecord::parse(m_common.state.assigned);
    Json missing = Json::Object{};

    for (const auto& [id, item] : m_chosenSoftware.assigned())
    {
        const auto it = m_common.state.products.find(id);
        if (it != m_common.state.products.end() && it->second.installed)
        {
            continue;
        }

        const std::string why = record.why(id, item);

        missing.set(id, Json()
                            .set("number", item.number)
                            .set("why", why.empty() && m_common.policy ? m_chosenSoftware.assignedWhy(id)
                                                                       : why)); // before a check nothing is known yet
    }

    if (missing.size() > 0)
    {
        json.set("missing", std::move(missing));
    }

    return json;
}

} // namespace updraft::legacy
