#pragma once
#include "updraft/fleet_ui/EncryptModel.h"
#include "updraft/fleet_ui/ScriptDesk.h"
#include "updraft/packager_ui/KeyModel.h"

namespace updraft::fleet_ui {

class ConsoleCore;

// The one question before a script is signed (ScriptRunDialog in a Qt Quick window): exactly what will run, where, and with
// which key. What is asked about is a copy, so nothing typed meanwhile changes what is signed.
class UPDRAFT_FLEET_UI_EXPORT RunReview : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("made by ConsoleDesk")
    Q_PROPERTY(QString name READ name NOTIFY changed FINAL)
    Q_PROPERTY(QString reach READ reach NOTIFY changed FINAL)                // "2 machines will run it · 1 offline (...)"
    Q_PROPERTY(QVariantList facts READ facts NOTIFY changed FINAL)           // name, value
    Q_PROPERTY(QStringList notes READ notes NOTIFY changed FINAL)
    Q_PROPERTY(QString fingerprint READ fingerprint NOTIFY changed FINAL)
    Q_PROPERTY(QStringList warnings READ warnings NOTIFY changed FINAL)
    Q_PROPERTY(bool counts READ counts NOTIFY changed FINAL)                 // the number of machines has to be typed in
    Q_PROPERTY(int expected READ expected NOTIFY changed FINAL)
    Q_PROPERTY(QString counted READ counted WRITE setCounted NOTIFY changed FINAL)
    Q_PROPERTY(updraft::fleet_ui::EncryptModel *encrypt READ encrypt CONSTANT FINAL)
    // Machines that can't get it, and why; "" for none. Nothing fills it yet.
    Q_PROPERTY(QString missed READ missed WRITE setMissed NOTIFY changed FINAL)
    Q_PROPERTY(bool canLeaveOut READ canLeaveOut WRITE setCanLeaveOut NOTIFY changed FINAL)   // its tick is shown only when it does something
    Q_PROPERTY(bool leaveOut READ leaveOut WRITE setLeaveOut NOTIFY changed FINAL)
    Q_PROPERTY(bool asksKey READ asksKey NOTIFY changed FINAL)               // false: this console does not sign it itself
    Q_PROPERTY(updraft::packager_ui::KeyModel *key READ key CONSTANT FINAL)
    Q_PROPERTY(QString second READ second NOTIFY changed FINAL)              // that it waits for a second signature
    Q_PROPERTY(bool canStage READ canStage NOTIFY changed FINAL)
    Q_PROPERTY(QString whyNot READ whyNot NOTIFY changed FINAL)
    Q_PROPERTY(QString problem READ problem NOTIFY changed FINAL)
public:
    using Answer = std::function<void(const ScriptDesk::Confirmation &)>;
    explicit RunReview(ConsoleCore *core, QObject *parent = nullptr);
    void ask(const ScriptDesk::Question &question, Answer answer);           // while one is open, another is not asked

    void cancel();                                                           // someone else signs in: the question goes

    QString name() const;
    QString reach() const;
    QVariantList facts() const;
    QStringList notes() const;
    QString fingerprint() const;
    QStringList warnings() const;
    bool counts() const { return RunRules::needsNumber(m_question.request.target, expected()); }
    int expected() const { return m_question.reach.machines(); }
    QString counted() const { return m_counted; }
    void setCounted(const QString &text);
    EncryptModel *encrypt() { return &m_encrypt; }
    QString missed() const { return m_missed; }
    void setMissed(const QString &text);
    bool leaveOut() const { return m_leaveOut; }
    void setLeaveOut(bool on);
    bool canLeaveOut() const { return m_canLeaveOut; }
    void setCanLeaveOut(bool can);
    bool asksKey() const { return m_asksKey; }
    void setAsksKey(bool on);
    packager_ui::KeyModel *key() { return &m_key; }
    QString second() const;
    bool canStage() const { return m_question.canStage; }
    QString whyNot() const;
    QString problem() const { return m_problem; }

    Q_INVOKABLE void run();
    Q_INVOKABLE void stage();
    Q_INVOKABLE void copyFingerprint() const;
    Q_INVOKABLE void close();                                                // nothing is signed

signals:
    void changed();
    void asked();
    void finished();

private:
    QString language() const;
    void finish(const ScriptDesk::Confirmation &c);
    ConsoleCore *m_core;
    ScriptDesk::Question m_question;
    Answer m_answer;
    EncryptModel m_encrypt;
    packager_ui::KeyModel m_key;
    QString m_counted, m_missed, m_problem;
    bool m_canLeaveOut = false, m_leaveOut = false, m_asksKey = true;
};

} // namespace updraft::fleet_ui
