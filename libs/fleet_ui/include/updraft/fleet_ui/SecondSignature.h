#pragma once
#include "updraft/fleet/CommandReview.h"
#include "updraft/fleet_ui/DialogHost.h"
#include "updraft/fleet_ui/Export.h"
#include "updraft/packager_ui/KeyField.h"
#include "updraft/fleet_ui/QtFleetClient.h"
#include "updraft/ui_style/Theme.h"

#include <QDialog>
#include <QFrame>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QTabWidget>
#include <QTableWidget>
#include <functional>
#include <vector>

namespace updraft::fleet_ui {

// Words about signatures for the console's tables: names come from this operator's own keys file, never from the server.
class UPDRAFT_FLEET_UI_EXPORT SignerText {
public:
    // Who signed a command, from a machine's result ("signers"); "" when it does not say (one publisher key).
    static QString of(const QJsonObject &result, const fleet::CommandKeys &keys);
    static QString refusal(const QString &code);              // "unknown key", or the code itself when it is not about keys
    static QString describe(const fleet::Command &c);         // "Install acme-app 2.1.0", "Run a script"
    static QString note(const fleet::CommandKeys &keys);      // the keys file in a sentence
};

// The operators' public keys (command_keys and require_cosign, as in the agents' config), read from a file. It names who
// signed and says which actions need two signatures, so everything that sends asks this one.
class UPDRAFT_FLEET_UI_EXPORT KeysFile : public QObject {
    Q_OBJECT
public:
    explicit KeysFile(QObject *parent = nullptr);
    void setFile(const QString &file);
    const QString &file() const { return m_file; }
    const fleet::CommandKeys &keys() const { return m_keys; }   // empty without a (good) file
    const QString &note() const { return m_note; }              // what it holds, or why it is not used

signals:
    void changed(const QString &file);

private:
    QString m_file, m_note;
    fleet::CommandKeys m_keys;
};

// Settings: which file that is.
class UPDRAFT_FLEET_UI_EXPORT KeysFileEdit : public QWidget {
    Q_OBJECT
public:
    explicit KeysFileEdit(KeysFile *keys, QWidget *parent = nullptr);
    const fleet::CommandKeys &keys() const { return m_keys->keys(); }
    QLineEdit *edit() const { return m_file; }
    QLabel *status() const { return m_status; }

private:
    KeysFile *m_keys;
    QLineEdit *m_file;
    QLabel *m_status;
};

// The commands waiting for a second person, each read from the bytes its first signer signed. Hidden while there are none.
class UPDRAFT_FLEET_UI_EXPORT PendingPanel : public QFrame {
    Q_OBJECT
public:
    explicit PendingPanel(QWidget *parent = nullptr);
    void setWaiting(const std::vector<fleet::CommandReview> &waiting, int unreadable, bool haveKeys);
    QString selected() const;   // the chosen command's id, "" when none
    QTableWidget *table() const { return m_table; }
    QPushButton *reviewButton() const { return m_review; }
    QLabel *title() const { return m_title; }
    QLabel *note() const { return m_note; }

signals:
    void reviewRequested(const QString &id);

protected:
    void changeEvent(QEvent *e) override;   // light <-> dark: tone colours are drawn again

private:
    void colourRows();
    QLabel *m_title, *m_note;
    QTableWidget *m_table;
    QPushButton *m_review;
};

// The second person's decision: all of the command, who signed it first, and Approve or Decline.
class UPDRAFT_FLEET_UI_EXPORT ReviewDialog : public QDialog {
    Q_OBJECT
public:
    enum class Decision { None, Approve, Decline };
    ReviewDialog(const fleet::CommandReview &review, const std::vector<std::string> &older, const QString &keyFile, QWidget *parent = nullptr);
    Decision decision() const { return m_decision; }
    QByteArray approval() const { return m_approval; }   // the signature over the bytes shown, for the server
    keys::KeyRef key() const { return m_keyField->key(); }
    packager_ui::KeyField *keyField() const { return m_keyField; }

    QLabel *first() const { return m_first; }
    QTableWidget *facts() const { return m_facts; }
    QTabWidget *texts() const { return m_texts; }
    QLineEdit *keyEdit() const { return m_key; }
    QLabel *problem() const { return m_problem; }
    QPushButton *approveButton() const { return m_approve; }
    QPushButton *declineButton() const { return m_decline; }

private:
    void approve();
    void fillFacts();
    void fillTexts();

    fleet::CommandReview m_review;
    QLabel *m_first, *m_problem;
    QFrame *m_firstFrame;
    QTableWidget *m_facts;
    QTabWidget *m_texts;
    QLineEdit *m_key;
    packager_ui::KeyField *m_keyField;
    QPushButton *m_approve, *m_decline;
    Decision m_decision = Decision::None;
    QByteArray m_approval;
};

// The commands that wait on the server for a second person, and the way a decision goes back to it.
class UPDRAFT_FLEET_UI_EXPORT PendingWatcher : public QObject {
    Q_OBJECT
public:
    struct Outcome {
        ReviewDialog::Decision decision = ReviewDialog::Decision::None;
        QByteArray approval;
        QString keyFile;
    };
    using Prompt = std::function<Outcome(const fleet::CommandReview &review, const std::vector<std::string> &older, const QString &keyFile)>;

    PendingWatcher(QtFleetClient *client, const DialogHost *host, QObject *parent = nullptr);
    void setKeys(const fleet::CommandKeys &keys);
    const fleet::CommandKeys &keys() const { return m_keys; }
    void setPrompt(Prompt prompt) { m_prompt = std::move(prompt); }   // tests answer in place of the dialog
    // A window with a sheet of its own shows the command and calls decide() when the person has.
    using Ask = std::function<void(const fleet::CommandReview &review, const std::vector<std::string> &older)>;
    void setAsk(Ask ask) { m_ask = std::move(ask); }
    void decide(const QString &id, const Outcome &o);
    void refresh();
    void review(const QString &id);
    const std::vector<fleet::CommandReview> &waiting() const { return m_waiting; }
    int unreadable() const { return m_unreadable; }   // more that this version can't read
    qint64 highestSerial() const;   // among those waiting: their serials are taken

signals:
    void changed();
    void notice(const QString &text, updraft::ui_style::Tone tone);

private:
    void open();
    void post(const QString &path, const QByteArray &body, const QString &done);

    QtFleetClient *m_client;
    fleet::CommandKeys m_keys;
    base::Json m_answer;   // the server's last answer, read again when the keys change
    std::vector<fleet::CommandReview> m_waiting;
    int m_unreadable = 0;
    Prompt m_prompt;
    Ask m_ask;
    QString m_keyFile;
};

} // namespace updraft::fleet_ui
