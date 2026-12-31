#include "PlaceOffers.h"

#include "../Plain.h"
#include "updraft/console_core/ConsoleCore.h"
#include "updraft/console_core/JoinDesk.h"
#include "updraft/fleet_forms/FleetSorting.h"
#include "updraft/fleet_forms/QtFleetClient.h"
#include "updraft/fleet_ui/MachineSettingsDesk.h"

#include <QJsonArray>
#include <QJsonObject>
#include <QStringList>

#include <algorithm>

namespace updraft::fleet_ui
{

PlaceOffers::PlaceOffers(ConsoleCore* core, const SettingPlaces& places)
    : m_core(core),
      m_places(places),
      m_rows({ "text", "line" }),
      m_kind(MachineSettingsDesk::Groups)
{}

bool PlaceOffers::setKind(int kind)
{
    if (kind == m_kind || kind < MachineSettingsDesk::Categories || kind > MachineSettingsDesk::Machines)
    {
        return false;
    }

    m_kind = kind;
    show();
    return true;
}

bool PlaceOffers::setSearch(const QString& search)
{
    if (search == m_search)
    {
        return false;
    }

    m_search = search;
    show();
    return true;
}

void PlaceOffers::show()
{
    Offers found;

    if (m_kind == MachineSettingsDesk::Categories)
    {
        categories(&found);
    }

    if (m_kind == MachineSettingsDesk::Groups)
    {
        groups(&found);
    }

    if (m_kind == MachineSettingsDesk::Machines)
    {
        machines(&found);
    }

    QList<QVariantMap> rows;

    for (const auto& [key, row] : found)
    {
        rows << row;
    }

    const auto isBefore = [](const QVariantMap& a, const QVariantMap& b)
    {
        return a["text"].toString().localeAwareCompare(b["text"].toString()) < 0;
    };

    std::ranges::stable_sort(rows, isBefore);
    m_rows.put(rows);
}

void PlaceOffers::add(Offers* found, const SettingPlaces::Place& place, const QString& text, const QString& line) const
{
    if (!(text + u' ' + place.name).contains(m_search.trimmed(), Qt::CaseInsensitive))
    {
        return;
    }

    (*found)[SettingPlaces::keyOf(place)] =
    {
        {
            "key",
            SettingPlaces::keyOf(place)
        },
        {
            "text",
            text
        },
        {
            "line",
            line
        }
    };
}

void PlaceOffers::categories(Offers* found) const
{
    for (const auto& category : m_core->sorting()->categories().all())
    {
        for (const auto& value : category.values)
        {
            const SettingPlaces::Place place
            {
                QStringLiteral("category"),
                Plain::q(category.tag(value))
            };

            add(found, place, m_places.nameOf(place), SettingPlaces::machines(m_places.machinesOf(place)));
        }
    }
}

void PlaceOffers::groups(Offers* found) const
{
    for (const QString& group : m_places.reportedGroups())
    {
        const SettingPlaces::Place place
        {
            QStringLiteral("group"),
            group
        };

        add(found, place, place.name, SettingPlaces::machines(m_places.machinesOf(place)));
    }
}

void PlaceOffers::machines(Offers* found) const
{
    for (const QJsonValue& machine : m_core->client()->machines())
    {
        const SettingPlaces::Place place
        {
            QStringLiteral("machine"),
            machine.toObject().value(u"id").toString()
        };

        add(found, place, m_places.nameOf(place), place.name);
    }

    for (const auto& joined : m_core->joinDesk()->machines())
    {
        const SettingPlaces::Place place
        {
            QStringLiteral("machine"),
            Plain::q(joined.machine)
        };

        add(found, place, m_places.nameOf(place), place.name);
    }
}

QString PlaceOffers::none() const
{
    if (m_rows.count() > 0)
    {
        return {};
    }

    if (!m_search.trimmed().isEmpty())
    {
        return MachineSettingsDesk::tr("Nothing fits.");
    }

    static const QStringList none
    {
        MachineSettingsDesk::tr(
            "No category has values yet. Categories are made on the Software page."),
        MachineSettingsDesk::tr("No machine has reported a group yet."),
        MachineSettingsDesk::tr("No machine has reported or joined yet.")
    };

    return none[m_kind];
}

} // namespace updraft::fleet_ui
