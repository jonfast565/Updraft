#include "updraft/fleet_forms/RoleGate.h"

namespace updraft::fleet_ui
{

QString RoleGate::why(const char* role) const
{
    if (!m_session)
    {
        return {};
    }

    if (!m_session->owes.empty())
    {
        return QStringLiteral("Finish setting up your account first.");
    }

    return QStringLiteral("Needs the %1 role. You are signed in as %2.")
        .arg(QString::fromLatin1(role), QString::fromStdString(m_session->role));
}

} // namespace updraft::fleet_ui
