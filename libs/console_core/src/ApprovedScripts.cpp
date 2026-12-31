#include "updraft/console_core/ApprovedScripts.h"

#include <QJsonArray>

namespace updraft::fleet_ui
{

std::optional<ApprovedScripts::Entry> ApprovedScripts::find(const QString& command) const
{
    const auto it = m_entries.constFind(command);

    return it == m_entries.constEnd() ? std::nullopt : std::optional<Entry>(*it);
}

} // namespace updraft::fleet_ui
