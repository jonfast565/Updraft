// +--------------------------------------------------------------------------------------------------+
// | File:        FleetDesk.h                                                                         |
// | Description: "Main key" on the page Keys: the root certificate a person chose for this computer, |
// |              and who may approve by the newest trust file it approved.                           |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/fleet_forms/FleetTrust.h"
#include "updraft/fleet_forms/RowsModel.h"
#include "updraft/fleet_forms/SureQuestion.h"
#include "updraft/people_ui/Export.h"
#include "updraft/ui_style/Theme.h"

namespace updraft::fleet_ui
{

// "Main key" on the page Keys: the root certificate a person chose for this computer, and who may approve by the newest
// trust file it approved. What is shown is what keys::KnownFleet checked, never what a server only says.
class UPDRAFT_PEOPLE_UI_EXPORT FleetDesk : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("made by KeysDesk")
    Q_PROPERTY(bool known READ known NOTIFY changed FINAL)    // there is a root certificate
    Q_PROPERTY(QString fleet READ fleet NOTIFY changed FINAL) // its name
    Q_PROPERTY(QString print READ print NOTIFY changed FINAL) // its fingerprint, to be compared
    Q_PROPERTY(QString until READ until NOTIFY changed FINAL)
    Q_PROPERTY(QString file READ file NOTIFY changed FINAL)   // the trust file, "" for none
    Q_PROPERTY(QString words READ words NOTIFY changed FINAL) // what is missing
    Q_PROPERTY(updraft::quick_style::RowsModel* accounts READ accounts CONSTANT FINAL)
    Q_PROPERTY(QString commands READ commands CONSTANT FINAL)     // what "every command" stands for
    Q_PROPERTY(QString problem READ problem NOTIFY changed FINAL) // with the file that was chosen
    Q_PROPERTY(QString trouble READ trouble NOTIFY changed FINAL) // with the server's trust file
    Q_PROPERTY(QString said READ said NOTIFY changed FINAL)       // what choosing it did
public:
    using Pick = std::function<QString()>; // asks for a file; "" = cancelled
    FleetDesk(FleetTrust* trust, QtFleetClient* client, QObject* parent = nullptr);

    void setAsk(SureQuestion::Ask ask) { m_ask = std::move(ask); }

    void setPick(Pick pick) { m_pick = std::move(pick); }

    static QString
    printed(std::string_view publicKey); // a whole fingerprint in groups, on two lines: it is read out and compared

    bool known() const { return m_root.has_value(); }

    QString fleet() const { return m_root ? QString::fromStdString(m_root->name()) : QString(); }

    QString print() const { return m_root ? printed(m_root->key()) : QString(); }

    QString until() const;
    QString file() const;
    QString words() const;

    RowsModel* accounts() { return &m_accounts; }

    static QString commands();

    QString problem() const { return m_problem; }

    QString trouble() const { return m_trust->problem(); }

    QString said() const { return m_said; }

    Q_INVOKABLE void choose();

signals:
    void changed();

private:
    static QString q(const std::string& s);

    void look();
    static QVariantMap accountRow(const Account& account, base::TimePoint now);
    void say(const QString& problem, const QString& said = {});
    void take(const certs::Certificate& root,
              const std::string& before); // before: the root that was asked about, "" for none
    void use(const certs::Certificate& root);

    FleetTrust* m_trust;
    QtFleetClient* m_client;
    Pick m_pick;
    SureQuestion::Ask m_ask;
    std::optional<certs::Certificate> m_root;
    RowsModel m_accounts;
    QString m_problem;
    QString m_said;
};

} // namespace updraft::fleet_ui
