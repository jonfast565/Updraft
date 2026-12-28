// +--------------------------------------------------------------------------------------------------+
// | File:        Plain.h                                                                             |
// | Description: An approved value, part by part.                                                    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/fleet_ui/MachineSettingsDesk.h"

#include <QPointer>

namespace updraft::fleet_ui
{

// An approved value, part by part. Characters that don't show or turn the line around are named instead of drawn.
class Plain
{
public:
    static QString q(const std::string& s) { return QString::fromStdString(s); }

public:
    static QString text(const std::string& s);

    static QStringList lines(const base::Json& v, const QString& name = {});

private:
    static bool hidden(char32_t c);

    static bool looksOther(const QString& s)
    {
        bool number = false;

        s.toDouble(&number);
        return number || s.contains(QStringLiteral("⟨U+")) || s == MachineSettingsDesk::tr("On") ||
               s == MachineSettingsDesk::tr("Off") || s == MachineSettingsDesk::tr("nothing");
    }
};

} // namespace updraft::fleet_ui
