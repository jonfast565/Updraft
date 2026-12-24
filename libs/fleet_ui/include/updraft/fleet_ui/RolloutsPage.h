#pragma once
#include "updraft/fleet_ui/Export.h"
#include "updraft/fleet_ui/ScriptOutputView.h"
#include "updraft/fleet_ui/SecondSignature.h"

#include <QJsonArray>
#include <QLabel>
#include <QPushButton>
#include <QTableWidget>
#include <QWidget>

namespace updraft::fleet_ui {

// The signed commands that have been sent, with how each is going on the machines. A command whose failures pass a
// threshold is flagged and offers a roll back.
class UPDRAFT_FLEET_UI_EXPORT RolloutsPage : public QWidget {
    Q_OBJECT
public:
    static constexpr double kFailureThreshold = 0.2;   // 20% of the machines that have answered
    static constexpr int kMinAnswers = 3;              // ...but never on fewer than this many answers

    explicit RolloutsPage(QWidget *parent = nullptr);
    void setCommands(const QJsonArray &commands);
    void setKept(const QString &text);   // RemovedText::kept: how far back the list goes, "" = no limit

    // failed / (applied + failed); refusals (signature, window, held) are shown but are not the update failing.
    static double failureRate(const QJsonObject &command, int *answers = nullptr);
    static bool tripped(const QJsonObject &command);
    static QString statusText(const QJsonObject &command);
    static QString describe(const QJsonObject &command);   // "Install acme-app 2.1.0"

    QTableWidget *table() const { return m_table; }
    QPushButton *pushButton() const { return m_push; }
    QPushButton *rollbackButton() const { return m_rollback; }
    QPushButton *resultsButton() const { return m_results; }
    QPushButton *againButton() const { return m_again; }
    QPushButton *retryButton() const { return m_retry; }
    QLabel *guard() const { return m_guard; }
    QLabel *kept() const { return m_kept; }
    PendingPanel *pending() const { return m_pending; }
    ScriptOutputView *scriptView() const { return m_script; }
    QString selectedCommand() const;   // the id of the selected row, "" when none

signals:
    void pushRequested();
    void rollbackRequested(const QString &product, const QString &commandId);   // of the push to undo
    void againRequested(const QString &commandId);     // the same command, to the same machines
    void retryRequested(const QString &commandId);     // ...only to those where it failed
    void resultsRequested(const QString &commandId);   // the combined results of the selected command
    void scriptSelected(const QString &commandId);   // a run-script row was chosen ("" when the selection is something else)

private:
    void selectionChanged();
    QTableWidget *m_table;
    QPushButton *m_push, *m_rollback, *m_results, *m_again, *m_retry;
    QLabel *m_guard, *m_none, *m_kept;
    ScriptOutputView *m_script;
    PendingPanel *m_pending;   // commands waiting for a second signature, above the sent ones
    QString m_shownScript;
};

} // namespace updraft::fleet_ui
