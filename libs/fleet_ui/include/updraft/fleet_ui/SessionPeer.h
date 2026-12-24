#pragma once
#include "updraft/certs/MachineVouch.h"
#include "updraft/fleet_ui/QtFleetClient.h"

#include <QObject>
#include <QSettings>

#include <functional>
#include <string>

namespace updraft::fleet_ui {

// By which key a machine is recognised: the one somebody of the fleet vouched for, or one the operator compares, who with that
// vouches for it. All a session window knows about trust in a machine goes through here.
class UPDRAFT_FLEET_UI_EXPORT SessionPeer : public QObject {
    Q_OBJECT
public:
    // `settings` keeps what the machines were called.
    SessionPeer(QtFleetClient *client, QSettings *settings, QString machine, QString name, QObject *parent = nullptr);

    // key: the one that has to answer. "" = the operator compares it before anything is sent to it. why: there is to be no session at all.
    using Known = std::function<void(const QString &why, const std::string &key)>;
    void look(Known then);

    bool is(const std::string &answered) const { return answered == m_enrolled.key; }   // another one can't even be compared
    QString doubt() const;                          // why it has to be compared
    void recognised();                              // it had the key it has to have
    void compared();                                // the operator's word that it is the machine
    static QString print(const std::string &key);   // what is compared

private:
    void read(const QJsonObject &enrolment, const Known &then);
    void vouch();
    QString knownAs() const;                        // what this console called it last time, "" = never connected

    QtFleetClient *m_client;
    QSettings *m_settings;
    QString m_machine, m_name;
    certs::EnrolledMachine m_enrolled;              // as the fleet server lists it, checked here
};

} // namespace updraft::fleet_ui
