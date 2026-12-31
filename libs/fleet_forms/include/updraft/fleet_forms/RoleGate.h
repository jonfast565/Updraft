// +--------------------------------------------------------------------------------------------------+
// | File:        RoleGate.h                                                                          |
// | Description: What the role of whoever is signed in allows, and why not.                          |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/fleet_client/Session.h"
#include "updraft/fleet_forms/Export.h"

#include <QObject>

#include <optional>

namespace updraft::fleet_ui
{

// What the role of whoever is signed in allows, and why not. It is a courtesy: the server refuses the request whatever
// the console shows.
class UPDRAFT_FLEET_FORMS_EXPORT RoleGate : public QObject
{
    Q_OBJECT
public:
    explicit RoleGate(QObject* parent = nullptr)
        : QObject(parent)
    {}

    void setSession(const std::optional<fleet_client::Session>& session)
    {
        m_session = session;
    } // nullopt: not known yet, nothing is held back

    bool may(const char* role) const { return !m_session || m_session->may(role); }

    QString why(const char* role) const;

private:
    std::optional<fleet_client::Session> m_session;
};

} // namespace updraft::fleet_ui
