#pragma once
#include "updraft/ui/QtAgentClient.h"
#include "updraft/ui/Export.h"

#include <QFrame>
#include <QJsonObject>
#include <QLabel>
#include <QPushButton>
#include <QTableWidget>

namespace updraft::ui {

// The work the agent has under way, waiting or paused (installs, and the scripts and downloads the fleet sent), with
// Stop, Pause and Resume for the selected piece. A button is on only when the agent's `work` list says it would take
// that step now; the agent's answer, a refusal included, is shown under the buttons and handed on (answered).
class UPDRAFT_UI_EXPORT WorkPanel : public QFrame {
    Q_OBJECT
public:
    explicit WorkPanel(QtAgentClient *agent, QWidget *parent = nullptr);

    QTableWidget *table() const { return m_table; }
    QPushButton *stopButton() const { return m_stop; }
    QPushButton *pauseButton() const { return m_pause; }
    QPushButton *resumeButton() const { return m_resume; }
    QLabel *note() const { return m_note; }

    // Asks the agent to stop, pause or resume one entry of its work list.
    void request(const QString &op, const QJsonObject &work);
    // The state the table shows, e.g. to say on the progress card that the install holds.
    static bool held(const QJsonObject &work) { return work.value(u"state").toString() == u"paused"; }

    static bool allows(const QJsonObject &work, const QString &op);
    static QJsonObject forJob(const QJsonArray &work, int job);   // the entry for an install job, or {}
    static QString describe(const QJsonObject &work);              // "Update acme-app 2.0.0", "Script from the fleet"
    static QString stateText(const QJsonObject &work);
    // What to tell the user about the agent's answer; `refused` when it did not take the step.
    static bool stopped(const QJsonObject &job);                  // it ended because somebody stopped it, which is no failure
    static QString answerText(const QString &op, const QString &error, bool pending);

signals:
    void answered(const QString &text, bool refused);

private:
    void refresh();
    void refreshButtons();
    void onAnswer(const QString &op, const QString &error, bool pending);
    QJsonObject selected() const;
    static QString key(const QJsonObject &work);

    QtAgentClient *m_agent;
    QTableWidget *m_table;
    QPushButton *m_stop, *m_pause, *m_resume;
    QLabel *m_note;
    QJsonArray m_work;
    QString m_waitingFor;   // the work a "pausing" answer is about, until the agent's list says it holds
};

} // namespace updraft::ui
