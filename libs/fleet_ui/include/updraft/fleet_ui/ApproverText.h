// +--------------------------------------------------------------------------------------------------+
// | File:        ApproverText.h                                                                      |
// | Description: Words about signatures for the console's tables: names come from the trust file,    |
// |              never from the server.                                                              |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/fleet/Command.h"
#include "updraft/fleet_ui/Export.h"
#include "updraft/model/Trust.h"

#include <QJsonObject>
#include <QString>

namespace updraft::fleet_ui
{

// Words about signatures for the console's tables: names come from the trust file, never from the server.
class UPDRAFT_FLEET_UI_EXPORT ApproverText
{
public:
    // Who approved a command, from a machine's result ("approvers"); "" when it does not say.
    static QString of(const QJsonObject& result, const Trust& trust);
    static QString refusal(const QString& code);      // "unknown key", or the code itself when it is not about keys
    static QString describe(const fleet::Command& c); // "Install acme-app 2.1.0", "Run a script"
};

} // namespace updraft::fleet_ui
