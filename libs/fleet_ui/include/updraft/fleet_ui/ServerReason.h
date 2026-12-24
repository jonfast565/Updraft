#pragma once
#include <QString>

namespace updraft::fleet_ui {

// Why the server refused something, or words for when it gave no reason.
class ServerReason {
public:
    static QString text(int status, const QString &message)
    {
        if (status == 0) return QStringLiteral("Can't reach the fleet server.");
        QString m = message.isEmpty() ? QStringLiteral("The server refused it (%1).").arg(status) : message;
        m[0] = m[0].toUpper();
        return m.endsWith(u'.') ? m : m + u'.';
    }
};

} // namespace updraft::fleet_ui
