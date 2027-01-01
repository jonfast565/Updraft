// +--------------------------------------------------------------------------------------------------+
// | File:        JoinDesk.h                                                                          |
// | Description: Which machines are in the fleet, and the codes they join with.                      |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/console_core/Export.h"
#include "updraft/fleet_forms/QtFleetClient.h"
#include "updraft/keys/MachineDesk.h"
#include "updraft/ui_style/Theme.h"

#include <QObject>
#include <QString>
#include <QStringList>

#include <functional>
#include <optional>
#include <vector>

namespace updraft::fleet_ui
{

// Which machines are in the fleet, and the codes they join with. What the server says of a machine's key is checked
// here with this person's keys and the trust file (keys::MachineDesk); vouching is approved on this computer.
class UPDRAFT_CONSOLE_CORE_EXPORT JoinDesk : public QObject
{
    Q_OBJECT
public:
    using Machine = certs::EnrolledMachine;
    using Then = std::function<void(bool ok, const QString& why)>;

    explicit JoinDesk(QtFleetClient* client, QObject* parent = nullptr);

    void load();
    void poll();  // by a timer: it keeps nobody signed in
    void empty(); // somebody else signs in

    bool known() const { return m_known; } // the server has answered

    const QString& problem() const { return m_problem; } // why the last answer brought nothing

    const std::vector<Machine>& machines() const { return m_machines; }

    const Machine* find(const QString& id) const;

    const QJsonArray& codes() const { return m_codes; }

    // The fingerprint of this server's key while the trust file says nothing of it, "" = it does, or it has none.
    QString unlistedServer() const;

    int oldPort() const { return m_oldPort; } // of this server's way in for old systems, 0 = it has none

    QStringList fitting() const;                   // joined with a code of this person: vouched for with one click
    int waiting() const;                           // how many a person should look at
    QString nameOf(const QString& id) const;       // as in the machines list, or the start of its id
    std::string reported(const QString& id) const; // what it is called as far as the server says, "" = it tells no name
    QString
    doubt(const QString& id) const; // why a machine may not be the one it is called; "" = somebody vouched for its name
    QString
    doubts(const std::vector<std::string>& ids) const; // the same for several: the first three, and how many more
    bool renamed(const Machine& m) const; // somebody vouched for it under another name, or before it had one

    QUrl server() const { return m_client->server(); }

    // Only for keys and names a person is sure of: it joined with their code, or the fingerprint was compared. The
    // names are those shown.
    void vouch(const QStringList& ids);
    void setAccess(const QStringList& ids, const QString& access); // "shut", "open", "again"
    // Makes a code, tells the server its hash, and gives the text to `done`; it is not kept.
    void newCode(const keys::MachineDesk::CodeFor& what,
                 std::function<void(const QString& code, const QString& why)> done);
    void removeCode(const QString& hash);
    // What goes with a code: a command, or the settings of a machine that joins by itself. Both hold its secret half.
    static QString command(const QString& code);   // for a machine on the server's network, which finds it
    QString farCommand(const QString& code) const; // for one elsewhere
    QByteArray
    settingsFile(const QString& code,
                 bool old) const; // agent.json, or config.jsn for an old system; empty without the root certificate
    static QString saveSettings(const QString& path,
                                const QByteArray& text); // readable only by its owner; why not, or ""

    QString standing(const Machine& m) const;
    ui_style::Tone tone(const Machine& m) const;
    bool wrong(const Machine& m) const; // its key may be somebody else's

    bool waits(const Machine& m) const { return wrong(m) || canVouch(m); }

    bool canVouch(const Machine& m) const
    {
        return m.access == "open" && (m.standing != Machine::Standing::Vouched || renamed(m));
    }

    static QString fingerprint(const Machine& m); // of the key the server shows

    static bool isItsKey(const Machine& m, const QString& given) { return given.trimmed() == fingerprint(m); }

    static QString otherKey(const Machine& m); // another key asked to join in its place, "" = none did

    static QString notItsKey()
    {
        return QStringLiteral(
            "That is not the fingerprint of the key the server has. Somebody else may be in its place.");
    }

    static QString fingerprintLabel()
    {
        return QStringLiteral("Its fingerprint, as the machine shows it (updraftd fingerprint):");
    }

    static QString day(const std::string& iso);

signals:
    void changed();
    void said(const QString& text, updraft::ui_style::Tone tone);

private:
    static QString q(const std::string& s);
    static keys::MachineDesk mine();

    void take(int status, const QJsonObject& body);

    struct Work
    {
        QByteArray method;
        QString path;
        QByteArray body;
    };

    void inTurn(std::vector<Work> work, const QString& done);

    QtFleetClient* m_client;
    std::vector<Machine> m_machines;
    QJsonArray m_codes;
    int m_oldPort = 0;
    VouchedServer m_server;
    int m_turn = 0; // answers for somebody who has signed out are dropped
    QString m_problem;
    bool m_known = false;
};

} // namespace updraft::fleet_ui
