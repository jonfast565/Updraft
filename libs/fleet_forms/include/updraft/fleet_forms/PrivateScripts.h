// +--------------------------------------------------------------------------------------------------+
// | File:        PrivateScripts.h                                                                    |
// | Description: Scripts in the console, which the fleet server can't read: who can be sent one,     |
// |              sealing it for them, and opening what comes back.                                   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/certs/EnrolledMachine.h"
#include "updraft/fleet_forms/Export.h"
#include "updraft/fleet_forms/PushPlanner.h"
#include "updraft/fleet_forms/QtFleetClient.h"
#include "updraft/keys/KeyRef.h"
#include "updraft/sealed_script/PageReader.h"
#include "updraft/sealed_script/Recipients.h"

#include <QPointer>

namespace updraft::fleet_ui
{

// Scripts in the console, which the fleet server can't read: who can be sent one, sealing it for them, and opening what
// comes back. It reads the client's answers on their way in, so every view gets clear text or the reason there is none.
class UPDRAFT_FLEET_FORMS_EXPORT PrivateScripts : public QObject
{
    Q_OBJECT
public:
    using Machines = std::vector<certs::EnrolledMachine>;

    // Who of these machines can be sent a script.
    struct UPDRAFT_FLEET_FORMS_EXPORT Offer
    {
        // left: that can't, and may be left out
        int ready = 0;
        int left = 0;
        QString problem;              // why it can't be sent as it is, in words
        std::vector<std::string> ids; // the ready ones
        QStringList names;
        QString readers() const; // who will be able to read it
    };

    // Whom a script goes to. Which machines a group or "everyone" means is the server's word, and can change while a
    // person reads.
    struct To
    {
        bool leaveOut = false;                             // without those that can't be sent it, instead of not at all
        std::optional<std::vector<std::string>> seen = {}; // the ids that were shown: with any others it is not sealed
    };

    explicit PrivateScripts(QtFleetClient* client, QObject* parent = nullptr);
    ~PrivateScripts() override;
    void setMachines(Machines machines); // which joined, and whose keys somebody vouched for (JoinDesk)
    void setTrust(const Trust& trust);

    void refresh() { emit listWanted(); } // before somebody decides by it

    Offer offer(const PushTarget& target, bool leaveOut) const;
    // The command with its script sealed to the machines it means now, the approval key, and whoever may approve it as
    // the second person.
    BuiltCommand seal(const fleet::Command& command, const keys::KeyRef& which, const To& whom);
    std::optional<fleet::Script> open(const fleet::Command& command); // with the keys given so far and the saved ones
    std::optional<fleet::FileJob> openFiles(const fleet::Command& command); // the same for a file operation
    // What a machine wrote for whoever may see its files (PageReader::letter); nothing, and why, when it stays closed.
    std::optional<std::string> letter(const std::string& about, const std::string& machine, const std::string& base64,
                                      std::string* why);
    QString openWith(const keys::KeyRef& which); // from now on what is sealed to this key opens; why not, or ""
    bool openWithSaved(QString* why); // the same with every key saved here, the retired ones too; false when none is

    void savedKeysChanged() { m_triedSaved = false; }

    std::size_t keys() const { return m_reader.keys(); }

    static QString aboutReaders();                  // the longer explanation
    static QString noteText(const QString& sealed); // of an answer's "sealed"; "" for none

signals:
    void changed(); // other machines can be sent one
    void listWanted();

private:
    std::vector<std::string> keysOf(const std::string& machine) const;
    void addKey(const std::string& secretKey);
    base::Json read(const std::string& path, base::Json answer);

    QPointer<QtFleetClient> m_client;
    Machines m_machines;
    Trust m_trust;
    sealed_script::PageReader m_reader;
    bool m_triedSaved = false;
};

} // namespace updraft::fleet_ui
