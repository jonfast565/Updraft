#include "AboutPage.h"

#include "updraft/base/Json.h"
#include "updraft/base/Text.h"
#include "updraft/fleet/TaskBook.h"
#include "updraft/legacy/CentralSettings.h"
#include "updraft/legacy/Config.h"
#include "updraft/legacy/State.h"
#include "updraft/model/Catalog.h"
#include "updraft/model/ComputerDetails.h"
#include "updraft/model/KeyFingerprint.h"
#include "updraft/model/SettingsKeeper.h"
#include "updraft/model/SettingsSchema.h"

#include <algorithm>
#include <optional>

namespace updraft::legacy
{

using base::Text;

AboutPage::AboutPage(Common& common, OwnComputer& ownComputer, HelpDesk& helpDesk)
    : m_common(common),
      m_ownComputer(ownComputer),
      m_helpDesk(helpDesk)
{}

// Which scripts run by themselves, and when next: names and times, nothing of what they do.
void AboutPage::addSchedules(Facts* out) const
{
    fleet::TaskBook tasks;

    tasks.restore(m_common.state.tasks);

    for (const auto& t : tasks.coming(m_common.host.now()))
    {
        out->push_back({ "Scheduled script", t.name + ", " + (t.next ? Common::when(*t.next) : "paused") });
    }
}

std::vector<std::pair<std::string, std::string>> AboutPage::facts() const
{
    Facts out;

    m_helpDesk.addHealth(&out);
    m_helpDesk.addHelp(&out);
    addSchedules(&out);

    for (const auto& [name, value] : Facts
    {
        { "Updraft", Common::version().toString() },
        { "Platform", m_common.host.platform() },
        { "Machine", m_common.machineId() },
        { "Updates from", m_common.config.updates.text() }
    })
    {
        out.push_back({ name, value });
    }

    if (const std::string fell = m_common.fell(); !fell.empty())
    {
        out.push_back({ "Opened again after", fell });
    }

    addDetails(&out);
    out.push_back(
    {
        "Policy serial", m_common.state.policies.lastSerial() < 0
                             ? "none yet"
                             : std::to_string(m_common.state.policies.lastSerial())
    });
    out.push_back(
    {
        "Trust file",
        (m_common.trust.file() ? std::to_string(m_common.trust.serial()) : "none yet") +
            (m_common.trustRefused.empty() ? "" : ". The newest was refused: " + m_common.trustRefused)
    });

    if (m_common.hasFleet())
    {
        addFleet(&out);
    }

    out.push_back({ "Updates", m_common.state.paused ? "paused" : "on" });

    if (const auto proxy =
            m_common.config.updates.web() ? m_common.host.proxyFor(m_common.config.updates.server()) : std::nullopt)
    {
        out.push_back({ "Proxy", proxy->text() });
    }

    addCatalogue(&out);

    if (!m_common.config.locks.empty())
    {
        out.push_back({ "Locked here", Text::join(m_common.config.locks, ", ") });
    }

    if (!m_common.config.hostGroups.empty())
    {
        out.push_back({ "Groups", Text::join(m_common.config.hostGroups, ", ") });
    }

    return out;
}

void AboutPage::addDetails(Facts* out) const
{
    const ComputerDetails computer = m_ownComputer.details();
    for (const auto& [name, value] :
    {
        std::pair{ "Computer name", computer.name },
        { "System", computer.system },
        { "Maker", computer.maker },
        { "Model", computer.model },
        { "Serial number", computer.serial },
        { "Processor", computer.processor },
        { "Signed in", computer.user },
        { "IP address", Text::join(computer.addresses, ", ") },
        { "MAC address", Text::join(computer.macs, ", ") }
    })
    {
        if (!value.empty())
        {
            out->push_back({ name, value });
        }
    }
}

void AboutPage::addFleet(Facts* out) const
{
    const State::Member& me = m_common.state.member;
    const SettingsKeeper keeper = SettingsKeeper::parse(m_common.state.settings);
    const auto sent = SettingsSchema::in(keeper.over(base::Json(base::Json::Object{})));

    const auto isInForce = [this](const auto* entry)
    {
        return !SettingsSchema::locked(entry->path, m_common.config.locks);
    };

    const auto inForce = std::count_if(sent.begin(), sent.end(), isInForce);
    const std::size_t ignored = CentralSettings::ignored(keeper, m_common.host).size();

    out->push_back(
    {
        "Fleet server", m_common.config.report.server->text() + (m_common.fleetTrouble.empty()
                                                                     ? me.joined() ? "" : ", not joined"
                                                                     : ": " + m_common.fleetTrouble)
    });

    if (me.joined())
    {
        out->push_back({ "Key of this computer", KeyFingerprint::of(std::string_view(me.key).substr(32)) });
    }

    addCommands(out);
    out->push_back(
        {
            "Settings by the fleet",
            std::to_string(inForce) + (ignored ? ", " + std::to_string(ignored) + " of them not possible here" : "")
        });
}

void AboutPage::addCommands(Facts* out) const
{
    const std::string more = std::string(m_common.config.scripts.enabled ? ", scripts" : "") +
                             (m_common.config.collect.enabled ? ", files" : "");

    out->push_back({ "Commands", m_common.config.report.commands ? "yes" + more : "no" });

    const Config::Desktop& desktop = m_common.config.desktop;
    if (m_common.host.screen())
    {
        out->push_back(
        {
            "Screen sharing", !desktop.enabled
                                  ? "no"
                                  : std::string(desktop.control ? "see and control" : "see") +
                                        (desktop.ask ? ", asks each time" : ", without asking")
        });
    }

    if (!m_common.state.commands.last.empty())
    {
        out->push_back({ "Last command", m_common.state.commands.last });
    }
}

void AboutPage::addCatalogue(Facts* out) const
{
    const Catalog* catalog = m_common.catalogue ? m_common.catalogue->current() : nullptr;

    out->push_back(
    {
        "Software catalogue", !m_common.catalogueTrouble.empty() ? m_common.catalogueTrouble
                              : catalog ? std::to_string(catalog->serial) + ", " +
                                              std::to_string(catalog->packages.size()) + " packages"
                                        : "none yet"
    });
    out->push_back(
    {
        "Vendors' installers", !m_common.config.external.enabled ? "off"
                               : m_common.config.external.withoutGrant
                                   ? "on, without a grant for its own products"
                                   : "as the catalogue allows"
    });
}

} // namespace updraft::legacy
