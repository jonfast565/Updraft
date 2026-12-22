#pragma once
#include "updraft/fleet_ui/LiveTimer.h"
#include "updraft/fleet_ui/QtFleetClient.h"
#include "updraft/fleet_ui/Export.h"
#include "updraft/fleet_ui/OutputPane.h"

#include <QHash>
#include <QJsonArray>
#include <QLabel>
#include <QPushButton>
#include <QTableWidget>
#include <QTimer>
#include <QWidget>

#include "updraft/fleet/CommandKeys.h"

namespace updraft::fleet_ui {

// A command on each machine: for run-script the outcome, exit code and checks, for an install or rollback how the install
// went; and the chosen machine's whole output or install log as it streams in. A view only: ScriptOutputWatcher feeds it.
class UPDRAFT_FLEET_UI_EXPORT ScriptOutputView : public QWidget {
    Q_OBJECT
public:
    explicit ScriptOutputView(QWidget *parent = nullptr);
    void setResults(const QJsonArray &machines);      // GET /admin/commands/<id>/machines "machines"
    void clearOutput();
    void appendChunks(const QJsonArray &chunks);      // GET .../output "chunks", in order
    void setState(bool running, bool final, bool truncated, const QString &removed = {}, const QString &sealed = {});   // removed: RemovedText::note
    QString selectedMachine() const;
    void setKeys(const fleet::CommandKeys &keys) { m_keys = keys; }   // names for the signers a machine reports
    QJsonObject selectedResult() const;               // its row of the last setResults(); empty without one
    const QJsonArray &machines() const { return m_machines; }
    void setMachineNames(const QHash<QString, QString> &names) { m_names = names; }   // machine id -> what the console calls it

    static QString checksText(const QJsonObject &machine);   // "2 of 3 passed: disk FAILED"
    static QString reasonText(const QJsonObject &machine);   // a snapshot op's refusal or failure in words, or ""
    static QString outcomeText(const QJsonObject &machine);  // "Running", "Passed", "Failed (exit)"

    QTableWidget *results() const { return m_results; }
    OutputPane *output() const { return m_output; }
    QPushButton *saveFilesButton() const { return m_saveFiles; }   // shown once a collect command's files are all here
    const QByteArray &files() const { return m_files; }            // sealed, as base64
    bool hasPictures() const;                                      // the agent's summary says there are VM screens
    QLabel *note() const { return m_note; }
    QPushButton *openKeyButton() const { return m_openKey; }   // shown for encrypted output nothing here opens

signals:
    void machineSelected(const QString &machine);
    void resultsChanged();
    void saveFilesRequested();
    void keyRequested();

private:
    QTableWidget *m_results;
    OutputPane *m_output;
    QLabel *m_note;
    QPushButton *m_saveFiles, *m_openKey;
    QByteArray m_files;
    fleet::CommandKeys m_keys;
    QJsonArray m_machines;
    QHash<QString, QString> m_names;
};

// Polls the server for the selected run-script command while it runs: the per-machine results, and the chosen machine's
// output from where the last page ended. It stops once that machine's result is final.
class UPDRAFT_FLEET_UI_EXPORT ScriptOutputWatcher : public QObject {
    Q_OBJECT
public:
    static constexpr int kPollMs = 3000;
    ScriptOutputWatcher(QtFleetClient *client, ScriptOutputView *view, QObject *parent = nullptr);
    void watch(const QString &commandId);   // "" stops
    QString command() const { return m_command; }

private:
    void poll();
    void again();   // the chosen machine's output from its start
    void fetchResults();
    void fetchOutput();
    void chooseMachine(const QString &machine);

    QtFleetClient *m_client;
    ScriptOutputView *m_view;
    LiveTimer m_timer;
    QString m_command, m_machine;
    qint64 m_after = 0;
    bool m_final = false, m_inFlight = false;
    int m_generation = 0;   // answers for an earlier command or machine are dropped
};

} // namespace updraft::fleet_ui
