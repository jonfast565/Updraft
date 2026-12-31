// +--------------------------------------------------------------------------------------------------+
// | File:        ServerReason.h                                                                      |
// | Description: Why the server refused something, or words for when it gave no reason.              |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <QString>

namespace updraft::fleet_ui
{

// Why the server refused something, or words for when it gave no reason.
class ServerReason
{
public:
    static QString text(int status, const QString& message)
    {
        if (status == 0)
        {
            return QStringLiteral("Can't reach the fleet server.");
        }

        QString currentText = message.isEmpty() ? QStringLiteral("The server refused it (%1).").arg(status) : message;
        currentText[0] = currentText[0].toUpper();

        return currentText.endsWith(u'.') ? currentText : currentText + u'.';
    }
};

} // namespace updraft::fleet_ui
