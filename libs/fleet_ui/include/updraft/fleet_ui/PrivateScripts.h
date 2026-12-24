#pragma once
#include "updraft/keys/SigningKey.h"
#include "updraft/fleet_ui/PushPlanner.h"
#include "updraft/fleet_ui/QtFleetClient.h"
#include "updraft/fleet_ui/SessionWindow.h"
#include "updraft/sealed_script/PageReader.h"
#include "updraft/sealed_script/ScriptSealer.h"
#include "updraft/ui_style/InfoBubble.h"

#include <QCheckBox>
#include <QHash>
#include <QLabel>
#include <QPointer>
#include <QPushButton>
#include <QSettings>

namespace updraft::fleet_ui {

// Encrypted scripts in the console: whose keys are known, sealing a script for them, and opening what comes back. It reads
// the client's answers on their way in, so every view gets clear text or the reason there is none. Only the keys that open
// output stay in memory, never a signing key.
class UPDRAFT_FLEET_UI_EXPORT PrivateScripts : public QObject {
    Q_OBJECT
public:
    // Whether a script for these machines can be encrypted.
    struct Offer {
        bool possible = false;
        bool lost = false;          // it could be before, so sending in clear takes a decision
        bool acceptable = false;    // a changed key that acceptKeys() may take
        QString problem;            // why not, in words
        QString keys;               // the new keys to compare, one a line
    };

    explicit PrivateScripts(QtFleetClient *client, QObject *parent = nullptr);
    ~PrivateScripts() override;
    void setKnownFile(const QString &file);       // shared with updraftctl; without one, keys are known until the console closes
    void setNeedsCosign(bool on) { m_cosign = on; }

    Offer offer(const PushTarget &target);
    void acceptKeys(const PushTarget &target);    // a person says the changed keys are right
    // The command with its script sealed to the machines it means now and to the signing key.
    BuiltCommand seal(const fleet::Command &command, const keys::KeyRef &which);
    QString sent(const QString &command);         // remembers the machines' keys; why not, or ""
    QString openWith(const keys::KeyRef &which);  // from now on output for this key opens; why not, or ""
    bool openWithSaved(QString *why);             // the same with every key saved here, the retired ones too; false when none is

    void savedKeysChanged() { m_triedSaved = false; }
    std::size_t keys() const { return m_reader.keys(); }

    static QString noteText(const QString &sealed);                              // of an answer's "sealed"; "" for none
    static void show(const QString &sealed, QLabel *note, QPushButton *open);    // colours a warning, and offers the key

private:
    sealed_script::Recipients recipients(const PushTarget &target, QString *why);
    void addKey(const std::string &signingKey);
    base::Json read(const std::string &path, base::Json answer);

    QPointer<QtFleetClient> m_client;
    QSettings m_settings;
    DeskPins m_pins;
    sealed_script::KnownMachines m_known;
    sealed_script::PageReader m_reader;
    QHash<QString, std::map<std::string, std::string>> m_sending;   // command -> the keys it was sealed to
    bool m_cosign = false, m_triedSaved = false;
};

// "Encrypt" in the dialogs that send a script. Ticked when it can be; when it could be before and now can't, it stays
// ticked and blocks until the person unticks it, so nobody sends a secret in clear by mistake.
class UPDRAFT_FLEET_UI_EXPORT EncryptChoice : public QWidget {
    Q_OBJECT
public:
    explicit EncryptChoice(QWidget *parent = nullptr);
    void setPrivate(PrivateScripts *scripts) { m_scripts = scripts; refresh(); }
    void setTarget(const PushTarget &target);
    void setCosigned(bool on) { if (on != m_cosigned) { m_cosigned = on; refresh(); } }
    bool on() const { return m_box->isChecked(); }
    bool blocked() const { return on() && !m_offer.possible; }

    QCheckBox *box() const { return m_box; }
    QLabel *note() const { return m_note; }
    QPushButton *acceptButton() const { return m_accept; }

signals:
    void changed();

protected:
    void changeEvent(QEvent *e) override;

private:
    void refresh();
    void describe();
    PrivateScripts *m_scripts = nullptr;
    PushTarget m_target;
    PrivateScripts::Offer m_offer;
    bool m_cosigned = false, m_declined = false;
    QCheckBox *m_box;
    QLabel *m_note;
    QPushButton *m_accept;
    ui_style::InfoBubble *m_info;
};

} // namespace updraft::fleet_ui
