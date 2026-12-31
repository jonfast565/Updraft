// +--------------------------------------------------------------------------------------------------+
// | File:        RunReview.h                                                                         |
// | Description: The one question before a script is approved: exactly what will run, where, and     |
// |              with which key.                                                                     |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/console_core/ScriptDesk.h"
#include "updraft/fleet_forms/PrivateScripts.h"
#include "updraft/fleet_forms/TimesForm.h"
#include "updraft/fleet_ui/Export.h"
#include "updraft/fleet_ui/RunRules.h"
#include "updraft/packager_ui/KeyModel.h"

namespace updraft::fleet_ui
{

class ConsoleCore;

// The one question before a script is approved: exactly what will run, where, and with
// which key. What is asked about is a copy, so nothing typed meanwhile changes what is approved.
class UPDRAFT_FLEET_UI_EXPORT RunReview : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("made by ConsoleDesk")
    Q_PROPERTY(QString name READ name NOTIFY changed FINAL)
    Q_PROPERTY(QString reach READ reach NOTIFY changed FINAL)      // "2 machines will run it · 1 offline (...)"
    Q_PROPERTY(QVariantList facts READ facts NOTIFY changed FINAL) // name, value
    Q_PROPERTY(QStringList notes READ notes NOTIFY changed FINAL)
    Q_PROPERTY(QString fingerprint READ fingerprint NOTIFY changed FINAL)
    Q_PROPERTY(QStringList warnings READ warnings NOTIFY changed FINAL)
    Q_PROPERTY(bool counts READ counts NOTIFY changed FINAL) // the number of machines has to be typed in
    Q_PROPERTY(int expected READ expected NOTIFY changed FINAL)
    Q_PROPERTY(QString counted READ counted WRITE setCounted NOTIFY changed FINAL)
    Q_PROPERTY(QString readers READ readers NOTIFY changed FINAL) // who will be able to read it
    Q_PROPERTY(QString aboutReaders READ aboutReaders CONSTANT FINAL)
    Q_PROPERTY(QString missed READ missed NOTIFY changed FINAL) // machines that can't get it, and why; "" for none
    Q_PROPERTY(bool canLeaveOut READ canLeaveOut NOTIFY changed FINAL)
    Q_PROPERTY(bool leaveOut READ leaveOut WRITE setLeaveOut NOTIFY changed FINAL)
    Q_PROPERTY(updraft::packager_ui::KeyModel* key READ key CONSTANT FINAL)
    Q_PROPERTY(updraft::fleet_ui::TimesForm* times READ times CONSTANT FINAL)
    Q_PROPERTY(QString verb READ verb NOTIFY changed FINAL)
    Q_PROPERTY(QString second READ second NOTIFY changed FINAL) // that it waits for a second signature
    Q_PROPERTY(bool canStage READ canStage NOTIFY changed FINAL)
    Q_PROPERTY(QString whyNot READ whyNot NOTIFY changed FINAL)
    Q_PROPERTY(QString problem READ problem NOTIFY changed FINAL)
public:
    using Answer = std::function<void(const ScriptDesk::Confirmation&)>;
    explicit RunReview(ConsoleCore* core, QObject* parent = nullptr);
    void ask(const ScriptDesk::Question& question, Answer answer); // while one is open, another is not asked

    void cancel(); // someone else signs in: the question goes

    QString name() const;
    QString reach() const;
    QVariantList facts() const;
    QStringList notes() const;
    QString fingerprint() const;
    QStringList warnings() const;

    bool counts() const { return RunRules::needsNumber(m_question.request.target, expected()); }

    int expected() const { return m_offer.problem.isEmpty() ? m_offer.ready : m_question.reach.machines(); }

    QString counted() const { return m_counted; }

    void setCounted(const QString& text);

    QString readers() const { return m_offer.problem.isEmpty() ? m_offer.readers() : QString(); }

    QString aboutReaders() const { return PrivateScripts::aboutReaders(); }

    QString missed() const { return m_missed; }

    bool leaveOut() const { return m_leaveOut; }

    void setLeaveOut(bool on);

    bool canLeaveOut() const { return m_offer.left > 0 && m_offer.ready > 0; }

    packager_ui::KeyModel* key() { return &m_key; }

    TimesForm* times() { return &m_times; }

    QString verb() const { return m_times.on() ? tr("Approve and schedule") : tr("Approve and run"); }

    QString second() const;

    bool canStage() const { return m_question.canStage && !m_times.on(); }

    QString whyNot() const;

    QString problem() const { return m_problem; }

    Q_INVOKABLE void run();
    Q_INVOKABLE void stage();
    Q_INVOKABLE void copyFingerprint() const;
    Q_INVOKABLE void close(); // nothing is approved

signals:
    void changed();
    void asked();
    void finished();

private:
    static QString q(const std::string& s);

    void look(); // who can be sent it now
    QString language() const;
    static void addFact(QVariantList* out, const QString& name, const QString& value);
    void addScript(QVariantList* out) const;
    void addLimits(QVariantList* out) const; // its checks, and its times
    void addTargets(QVariantList* out) const;
    void finish(const ScriptDesk::Confirmation& c);
    ConsoleCore* m_core;
    ScriptDesk::Question m_question;
    Answer m_answer;
    PrivateScripts::Offer m_offer; // as it would be sent, with or without them
    packager_ui::KeyModel m_key;
    TimesForm m_times;
    QString m_counted;
    QString m_missed;
    QString m_problem;
    bool m_leaveOut = false;
};

} // namespace updraft::fleet_ui
