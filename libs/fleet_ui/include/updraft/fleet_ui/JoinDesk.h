#pragma once
#include "updraft/fleet_ui/Export.h"
#include "updraft/fleet_ui/QtFleetClient.h"
#include "updraft/keys/MachineDesk.h"
#include "updraft/ui_style/Theme.h"

#include <QObject>
#include <QStringList>

#include <functional>
#include <optional>
#include <vector>

namespace updraft::fleet_ui {

// Which machines are in the fleet, and the codes they join with. What the server says of a machine's key is checked here with this
// person's keys and the trust file (keys::MachineDesk); vouching is signed on this computer.
class UPDRAFT_FLEET_UI_EXPORT JoinDesk : public QObject {
    Q_OBJECT
public:
    using Machine = certs::EnrolledMachine;
    using Then = std::function<void(bool ok, const QString &why)>;

    explicit JoinDesk(QtFleetClient *client, QObject *parent = nullptr);

    void load();
    const std::vector<Machine> &machines() const { return m_machines; }
    const Machine *find(const QString &id) const;
    const QJsonArray &codes() const { return m_codes; }
    int oldPort() const { return m_oldPort; }              // of this server's way in for old systems, 0 = it has none
    QStringList fitting() const;                           // joined with a code of this person: vouched for with one click
    QString nameOf(const QString &id) const;               // as in the machines list, or the start of its id
    std::string reported(const QString &id) const;         // what it is called as far as the server says, "" = it tells no name
    bool renamed(const Machine &m) const;                  // somebody vouched for it under another name, or before it had one
    QUrl server() const { return m_client->server(); }

    // Only for keys and names a person is sure of: it joined with their code, or the fingerprint was compared. The names are those shown.
    void vouch(const QStringList &ids);
    void setAccess(const QStringList &ids, const QString &access);     // "shut", "open", "again"
    // Makes a code, tells the server its hash, and gives the text to `done`; it is not kept.
    void newCode(const keys::MachineDesk::CodeFor &what, std::function<void(const QString &code, const QString &why)> done);
    void removeCode(const QString &hash);

    QString standing(const Machine &m) const;
    ui_style::Tone tone(const Machine &m) const;

signals:
    void changed();
    void said(const QString &text, updraft::ui_style::Tone tone);

private:
    struct Work { QByteArray method; QString path; QByteArray body; };
    void inTurn(std::vector<Work> work, const QString &done);

    QtFleetClient *m_client;
    std::vector<Machine> m_machines;
    QJsonArray m_codes;
    int m_oldPort = 0;
};

} // namespace updraft::fleet_ui
