#pragma once
#include "updraft/certs/MachineVouch.h"
#include "updraft/keys/SigningKey.h"
#include "updraft/fleet_ui/PushPlanner.h"
#include "updraft/fleet_ui/QtFleetClient.h"
#include "updraft/sealed_script/PageReader.h"
#include "updraft/sealed_script/Recipients.h"
#include "updraft/ui_style/InfoBubble.h"

#include <QCheckBox>
#include <QLabel>
#include <QPointer>
#include <QPushButton>

namespace updraft::fleet_ui {

// Scripts in the console, which the fleet server can't read: who can be sent one, sealing it for them, and opening what comes back. It reads
// the client's answers on their way in, so every view gets clear text or the reason there is none.
class UPDRAFT_FLEET_UI_EXPORT PrivateScripts : public QObject {
    Q_OBJECT
public:
    using Machines = std::vector<certs::EnrolledMachine>;
    // Who of these machines can be sent a script.
    struct Offer {
        int ready = 0, left = 0;    // left: that can't, and may be left out
        QString problem;            // why it can't be sent as it is, in words
        QString readers() const;    // who will be able to read it
    };

    explicit PrivateScripts(QtFleetClient *client, QObject *parent = nullptr);
    ~PrivateScripts() override;
    void setMachines(Machines machines);          // which joined, and whose keys somebody vouched for (JoinDesk)
    void setTrust(const Trust &trust) { m_trust = trust; }
    void refresh() { emit listWanted(); }         // before somebody decides by it

    Offer offer(const PushTarget &target, bool leaveOut) const;
    // The command with its script sealed to the machines it means now, the signing key, and whoever may sign it as the second person.
    BuiltCommand seal(const fleet::Command &command, const keys::KeyRef &which, bool leaveOut);
    std::optional<fleet::Script> open(const fleet::Command &command);   // with the keys given so far and the saved ones
    QString openWith(const keys::KeyRef &which);  // from now on what is sealed to this key opens; why not, or ""
    bool openWithSaved(QString *why);             // the same with every key saved here, the retired ones too; false when none is

    void savedKeysChanged() { m_triedSaved = false; }
    std::size_t keys() const { return m_reader.keys(); }

    static QString aboutReaders();                                              // the longer explanation
    static QString noteText(const QString &sealed);                              // of an answer's "sealed"; "" for none
    static void show(const QString &sealed, QLabel *note, QPushButton *open);    // colours a warning, and offers the key

signals:
    void changed();                               // other machines can be sent one
    void listWanted();

private:
    std::vector<std::string> keysOf(const std::string &machine) const;
    void addKey(const std::string &secretKey);
    base::Json read(const std::string &path, base::Json answer);

    QPointer<QtFleetClient> m_client;
    Machines m_machines;
    Trust m_trust;
    sealed_script::PageReader m_reader;
    bool m_triedSaved = false;
};

// Under a script that is about to be sent: who can read it, and whether the machines that can't be sent one are left out.
class UPDRAFT_FLEET_UI_EXPORT ScriptReaders : public QWidget {
    Q_OBJECT
public:
    explicit ScriptReaders(QWidget *parent = nullptr);
    void setPrivate(PrivateScripts *scripts);
    void setTarget(const PushTarget &target);
    bool leaveOut() const { return m_box->isChecked(); }
    bool blocked() const { return !m_offer.problem.isEmpty(); }

    QCheckBox *box() const { return m_box; }
    QLabel *note() const { return m_note; }

signals:
    void changed();

protected:
    void changeEvent(QEvent *e) override;

private:
    void refresh();
    void describe();
    QPointer<PrivateScripts> m_scripts;
    PushTarget m_target;
    PrivateScripts::Offer m_offer;
    QCheckBox *m_box;
    QLabel *m_note;
    ui_style::InfoBubble *m_info;
};

} // namespace updraft::fleet_ui
