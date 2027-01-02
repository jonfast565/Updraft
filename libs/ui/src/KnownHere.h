// +--------------------------------------------------------------------------------------------------+
// | File:        KnownHere.h                                                                         |
// | Description: What this computer has already, so that a setting's form offers it and nobody has   |
// |              to type it.                                                                         |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-02                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"
#include "updraft/settings/SettingDrafts.h"

#include <QMap>
#include <QString>
#include <QStringList>

namespace updraft::ui
{

// What this computer has already, so that a setting's form offers it and nobody has to type it.
class KnownHere
{
public:
    using Answers = QMap<QString, QStringList>; // as settings_ui::SettingForm::know() takes them

    // `looked`: what the agent's program found here, by setting; null while it still looks.
    static Answers of(const QString& path, const base::Json& looked, const settings::SettingDrafts& drafts);

private:
    static QStringList namesOf(const char* path, const settings::SettingDrafts& drafts);
};

} // namespace updraft::ui
