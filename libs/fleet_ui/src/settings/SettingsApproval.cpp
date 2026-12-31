#include "SettingsApproval.h"

#include "../Plain.h"
#include "SettingPlaces.h"
#include "updraft/base/Json.h"
#include "updraft/console_core/ConsoleCore.h"
#include "updraft/console_core/JoinDesk.h"
#include "updraft/fleet_forms/SessionController.h"
#include "updraft/fleet_ui/MachineSettingsDesk.h"
#include "updraft/model/SettingsSchema.h"
#include "updraft/settings_ui/SettingName.h"
#include "updraft/ui_style/Theme.h"

#include <QStringList>

#include <algorithm>
#include <map>
#include <string>

namespace updraft::fleet_ui
{

using base::Json;
using ui_style::Tone;
using Entry = SettingsSchema::Entry;
using Part = SettingsSchema::Part;
using settings_ui::SettingName;

SettingsApproval::SettingsApproval(ConsoleCore* core, FleetSettings& source, QObject* parent)
    : QObject(parent),
      m_core(core),
      m_source(source),
      m_rows({ "text", "value", "line" })
{}

keys::MachineDesk::Names SettingsApproval::names() const
{
    return [this](const std::string& m)
    {
        return m_core->joinDesk()->nameOf(Plain::q(m)).toStdString();
    };
}

QList<QVariantMap> SettingsApproval::describe(const FleetSettings::Waiting& all, const keys::MachineDesk::Names& names)
{
    std::map<std::pair<QString, QString>, std::vector<std::string>> changes;
    FleetSettings::Waiting software;

    for (const auto& waiting : all)
    {
        if (waiting.file.part == Part::Software)
        {
            software.push_back(waiting);
            continue;
        }

        for (const auto& change : changesOf(waiting))
        {
            changes[change].push_back(waiting.file.machine);
        }
    }

    QList<QVariantMap> rows;

    for (const auto& [what, on] : changes)
    {
        const QString line = MachineSettingsDesk::tr("%1: %2").arg(SettingPlaces::machines(int(on.size())),
                                                                   Plain::text(keys::MachineDesk::list(on, names)));
        rows << QVariantMap
        {
            {
                "key",
                what.first + u'\n' + what.second
            },
            {
                "text",
                what.first
            },
            {
                "value",
                what.second
            },
            {
                "line",
                line
            }
        };
    }

    for (const std::string& line : keys::MachineDesk::describe(software, names))
    {
        rows << QVariantMap
        {
            {
                "key",
                Plain::q(line)
            },
            {
                "text",
                MachineSettingsDesk::tr("Software")
            },
            {
                "value",
                Plain::text(line)
            },
            {
                "line",
                QString()
            }
        };
    }

    return rows;
}

std::vector<std::pair<QString, QString>> SettingsApproval::changesOf(const keys::MachineDesk::Waiting& waiting)
{
    std::vector<std::pair<QString, QString>> changes;

    for (const Entry& setting : SettingsSchema::entries())
    {
        if (setting.part != waiting.file.part)
        {
            continue;
        }

        // `before` is only the server's word, so what stays is told too
        const Json now = SettingsSchema::at(waiting.file.settings, setting.path);
        const bool gone = now.isNull() && !SettingsSchema::at(waiting.before, setting.path).isNull();

        if (now.isNull() && !gone)
        {
            continue;
        }

        const auto words = SettingName::of(setting.path);

        changes.emplace_back(QStringLiteral("%1: %2").arg(words.section, words.name),
                             gone ? MachineSettingsDesk::tr("Back to the machine's own")
                                  : Plain::lines(now).join(u'\n'));
    }

    return changes;
}

void SettingsApproval::ask()
{
    auto done = [this, turn = ++m_turn](const FleetSettings::Waiting& all, const QString& why)
    {
        if (turn != m_turn)
        {
            return;
        }

        if (!why.isEmpty())
        {
            return m_core->showNotice(why, Tone::Danger);
        }

        if (all.empty())
        {
            m_core->showNotice(MachineSettingsDesk::tr("Nothing waits for approval."), Tone::Neutral);
            return m_source.load();
        }

        m_shown = all;

        m_rows.put(describe(all, names()));
        emit wanted();
    };

    m_source.loadWaiting(std::move(done));
}

QString SettingsApproval::doubt() const
{
    std::vector<std::string> ids;

    for (const auto& w : m_shown)
    {
        if (std::ranges::find(ids, w.file.machine) == ids.end())
        {
            ids.push_back(w.file.machine);
        }
    }

    return m_core->joinDesk()->doubts(ids);
}

QString SettingsApproval::rest() const
{
    QStringList out;

    for (const std::string& line : keys::MachineDesk::rest(m_shown, names()))
    {
        out << Plain::text(line);
    }

    return out.join(u'\n');
}

void SettingsApproval::approve()
{
    const FleetSettings::Waiting all = m_shown;

    drop();

    if (!all.empty() && m_core->session()->gate()->may("operator"))
    {
        m_source.approve(all);
    }
}

void SettingsApproval::drop()
{
    ++m_turn;
    m_shown.clear();
    m_rows.put({});
    emit done();
}

} // namespace updraft::fleet_ui
