#pragma once
#include "updraft/ui/Export.h"
#include "updraft/ui/QtAgentClient.h"
#include "updraft/ui_style/Parts.h"

#include <QLabel>
#include <QProgressBar>
#include <QPushButton>
#include <QTableWidget>
#include <QTimer>

#include <functional>

namespace updraft::ui {

// What the agent is doing now (installs, and the scripts and downloads the fleet sent): how far it is, with Pause, Resume
// and Stop…. With more than one piece of work a list picks the one the bar and the buttons are about. A button is on only
// when the agent's `work` list says it would take that step now; its answer, a refusal included, is handed on.
class UPDRAFT_UI_EXPORT WorkPanel : public ui_style::Card {
    Q_OBJECT
public:
    explicit WorkPanel(QtAgentClient *agent, QWidget *parent = nullptr);

    QTableWidget *table() const { return m_table; }
    QLabel *title() const { return m_title; }
    QLabel *line() const { return m_line; }
    QProgressBar *bar() const { return m_bar; }
    QPushButton *stopButton() const { return m_stop; }
    QPushButton *pauseButton() const { return m_pause; }
    QPushButton *resumeButton() const { return m_resume; }
    // Asks before work is stopped; tests answer for themselves.
    std::function<bool(const QString &question, const QString &consequence, const QString &verb)> confirm;

    // Asks the agent to stop, pause or resume one entry of its work list.
    void request(const QString &op, const QJsonObject &work);
    static bool held(const QJsonObject &work) { return work.value(u"state").toString() == u"paused"; }
    static bool allows(const QJsonObject &work, const QString &op);
    static QJsonObject forJob(const QJsonArray &work, int job);   // the entry for an install job, or {}
    // The agent's list, with the running install in it from its first progress on.
    static QJsonArray pieces(const QJsonArray &work, const QJsonObject &progress);
    static QString describe(const QJsonObject &work);              // "Update acme-app 2.0.0", "Script from the fleet"
    static QString stateText(const QJsonObject &work);
    static QString phaseName(const QString &phase);
    static QString progressLine(const QJsonObject &progress);      // "Installing · step 2 of 5 · 40% · about 0:41 left"
    static QString stopConsequence(const QJsonObject &work);
    static bool stopped(const QJsonObject &job);                  // it ended because somebody stopped it, which is no failure
    // What to tell the user about the agent's answer.
    static QString answerText(const QString &op, const QString &error, bool pending);

signals:
    void answered(const QString &text, bool refused, bool pending);
    void idle();                                                   // nothing is under way any more

private:
    void refresh();
    void refreshTable(const QString &selectedKey);
    void refreshSelected();
    void stop();
    void onAnswer(const QString &op, const QString &error, bool pending);
    QJsonObject selected() const;
    static QString key(const QJsonObject &work);

    QtAgentClient *m_agent;
    QTableWidget *m_table;
    QLabel *m_title, *m_line;
    QProgressBar *m_bar;
    QPushButton *m_stop, *m_pause, *m_resume;
    QTimer m_tick;          // the time left keeps moving between two progress events
    QJsonArray m_work;
    QString m_waitingFor;   // the work a "pausing" answer is about, until the agent's list says it holds
};

} // namespace updraft::ui
