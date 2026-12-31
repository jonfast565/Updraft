// +--------------------------------------------------------------------------------------------------+
// | File:        ApprovedScripts.h                                                                   |
// | Description: The scripts this console approved and sent in this session, by command id: the one  |
// |              text the console can vouch for, because it is the text it approved.                 |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/console_core/Export.h"
#include "updraft/fleet/Script.h"

#include <QHash>
#include <QString>

#include <optional>

namespace updraft::fleet_ui
{

// The scripts this console approved and sent in this session, by command id: the one text the console can vouch for,
// because it is the text it approved. Everything else it shows comes from the (untrusted) server.
class UPDRAFT_CONSOLE_CORE_EXPORT ApprovedScripts
{
public:
    struct Entry
    {
        QString interpreter;
        QString body;
        std::optional<fleet::Script> whole =
            std::nullopt; // with its arguments, checks and time limit, which were approved too
    };

    void remember(const QString& command, const fleet::Script& s)
    {
        m_entries.insert(command, { QString::fromStdString(s.interpreter), QString::fromStdString(s.body), s });
    }

    std::optional<Entry> find(const QString& command) const;

    int count() const { return int(m_entries.size()); }

private:
    QHash<QString, Entry> m_entries;
};

} // namespace updraft::fleet_ui
