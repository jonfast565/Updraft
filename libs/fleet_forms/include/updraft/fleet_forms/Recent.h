// +--------------------------------------------------------------------------------------------------+
// | File:        Recent.h                                                                            |
// | Description: What was chosen before, in the app's own settings; without settings nothing is      |
// |              kept.                                                                               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/fleet_forms/Export.h"

#include <QSettings>
#include <QStringList>

namespace updraft::fleet_ui
{

// What was chosen before, in the app's own settings; without settings nothing is kept.
class UPDRAFT_FLEET_FORMS_EXPORT Recent
{
public:
    static constexpr int kKept = 5;

    static void setSettings(QSettings* settings) { s_settings = settings; }

    static QSettings* settings() { return s_settings; } // null: nothing is kept

    static QStringList list(const QString& kind);
    static QStringList files(const QString& kind); // the ones still there
    static void add(const QString& kind, const QString& value);

private:
    static QSettings* s_settings;
};

} // namespace updraft::fleet_ui
