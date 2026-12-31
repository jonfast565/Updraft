// +--------------------------------------------------------------------------------------------------+
// | File:        SessionPeer.h                                                                       |
// | Description: By which key a machine is recognised: the one somebody of the fleet vouched for, or |
// |              one the operator compares, who with that vouches for it.                            |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/certs/EnrolledMachine.h"
#include "updraft/fleet_forms/QtFleetClient.h"
#include "updraft/session_ui/Export.h"

#include <QObject>

#include <functional>
#include <string>

namespace updraft::fleet_ui
{

// By which key a machine is recognised: the one somebody of the fleet vouched for, or one the operator compares, who
// with that vouches for it. All a session window knows about trust in a machine goes through here.
class UPDRAFT_SESSION_UI_EXPORT SessionPeer : public QObject
{
    Q_OBJECT
public:
    // `name`: what the operator chose it by (shown()).
    SessionPeer(QtFleetClient* client, QString machine, QString name, QObject* parent = nullptr);

    // key: the one that has to answer. "" = the operator compares it before anything is sent to it. why: there is to be
    // no session at all.
    using Known = std::function<void(const QString& why, const std::string& key)>;
    void look(Known then);

    bool is(const std::string& answered) const
    {
        return answered == m_enrolled.key;
    } // another one can't even be compared

    QString doubt() const;                                             // why it has to be compared
    void compared();                                                   // the operator's word that it is the machine
    static QString shown(const QString& machine, const QString& name); // a machine's name as a session shows it
    static QString print(const std::string& key);                      // what is compared

private:
    void read(const QJsonObject& enrollment, const Known& then);
    void vouch();
    std::string reported() const; // the name, "" when it is only made from the id

    QtFleetClient* m_client;
    QString m_machine;
    QString m_name;
    certs::EnrolledMachine m_enrolled; // as the fleet server lists it, checked here
};

} // namespace updraft::fleet_ui
