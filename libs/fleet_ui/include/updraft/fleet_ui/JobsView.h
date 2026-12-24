#pragma once
#include "updraft/fleet/CommandKeys.h"
#include "updraft/fleet_ui/LiveTimer.h"
#include "updraft/fleet_ui/Export.h"
#include "updraft/fleet_ui/OutputPane.h"
#include "updraft/fleet_ui/QtFleetClient.h"
#include "updraft/code_edit/ScriptHighlighter.h"

#include <QHash>
#include <QJsonArray>
#include <QJsonObject>
#include <QLabel>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QTableWidget>
#include <QTimer>
#include <QWidget>
#include <optional>

namespace updraft::fleet_ui {

using code_edit::ScriptHighlighter;

// The scripts this console signed and sent in this session, by command id: the one text the console can vouch for, because
// it is the text it signed. Everything else it shows comes from the (untrusted) server.
class UPDRAFT_FLEET_UI_EXPORT SignedScripts {
public:
    struct Entry {
        QString interpreter, body;
        std::optional<fleet::Script> whole = std::nullopt;   // with its arguments, checks and time limit, which were signed too
    };
    void remember(const QString &command, const fleet::Script &s) { m_entries.insert(command, {QString::fromStdString(s.interpreter), QString::fromStdString(s.body), s}); }
    std::optional<Entry> find(const QString &command) const;
    int count() const { return int(m_entries.size()); }

private:
    QHash<QString, Entry> m_entries;
};

// Script text, read-only and coloured for its interpreter. Plain text only; nothing in it is ever run or followed.
class UPDRAFT_FLEET_UI_EXPORT ScriptPane : public QPlainTextEdit {
    Q_OBJECT
public:
    explicit ScriptPane(QWidget *parent = nullptr);
    void setScript(const QString &interpreter, const QString &body);
    void clearScript();
    ScriptHighlighter *highlighter() const { return m_highlighter; }

protected:
    void changeEvent(QEvent *e) override;   // light <-> dark: the colours are redrawn

private:
    ScriptHighlighter *m_highlighter;
};

// Every job the console's signed commands ran (a script, an install, a download...), newest first, with how it went; the
// chosen one's script text and output below. A view only: JobsWatcher feeds it.
class UPDRAFT_FLEET_UI_EXPORT JobsView : public QWidget {
    Q_OBJECT
public:
    enum class Source { None, Console, Server, Mismatch };

    explicit JobsView(QWidget *parent = nullptr);
    void setJobs(const QJsonArray &jobs);                         // GET /admin/jobs "jobs"
    void setMachineNames(const QHash<QString, QString> &names);   // machine id -> what the console calls it
    void setKeys(const fleet::CommandKeys &keys);                 // names for the signers the machines report
    // GET /admin/commands/<id>/script, with what this console signed (if it did) to compare it against.
    void showScript(const QJsonObject &answer, const std::optional<SignedScripts::Entry> &signedHere);
    void clearDetail();
    void appendOutput(const QJsonArray &chunks) { m_output->append(chunks); }
    void setOutputState(bool final, bool truncated, const QString &removed = {}, const QString &sealed = {});   // removed: RemovedText::note
    void setKept(const QString &text);        // RemovedText::kept: how far back the list goes, "" = no limit
    QString kept() const { return m_kept; }
    QJsonObject selectedJob() const;            // the one whose detail shows; empty when several are chosen
    QList<QJsonObject> selectedJobs() const;
    QString selectedCommand() const { return selectedJob().value(u"command").toString(); }
    QString selectedMachine() const { return selectedJob().value(u"machine").toString(); }
    Source source() const { return m_source; }

    static QString describe(const QJsonObject &job);   // "Script (bash)", "Install acme 2.1.0"
    static Source sourceOf(const QJsonObject &answer, const std::optional<SignedScripts::Entry> &signedHere);
    static QString sourceText(Source s);
    static QString metaText(const QJsonObject &script);   // "bash · 2 arguments · timeout 30 min · checks: exit0, log"

    QTableWidget *table() const { return m_table; }
    ScriptPane *script() const { return m_script; }
    OutputPane *output() const { return m_output; }
    QLabel *title() const { return m_title; }
    QLabel *sourceLabel() const { return m_sourceLabel; }
    QLabel *signers() const { return m_signers; }
    QLabel *meta() const { return m_meta; }
    QLabel *note() const { return m_note; }
    QPushButton *openKeyButton() const { return m_openKey; }
    QPushButton *stopButton() const { return m_stop; }
    QPushButton *pauseButton() const { return m_pause; }
    QPushButton *resumeButton() const { return m_resume; }
    QLabel *controlNote() const { return m_controlNote; }
    QPushButton *editButton() const { return m_edit; }
    QPushButton *resultsButton() const { return m_results; }
    QString shownInterpreter() const { return m_interpreter; }
    const QByteArray &shownBody() const { return m_body; }   // the exact text, which the pane does not give back
    // The shown script with its arguments, checks and time limit: what this console signed, else the server's copy.
    const fleet::Script &shownScript() const { return m_shown; }
    static fleet::Script scriptOf(const QJsonObject &answer);   // the "script" of GET /admin/commands/<id>/script

signals:
    void keptChanged();
    void keyRequested();
    void jobSelected(const QString &command, const QString &machine);   // both empty when nothing is selected
    void editRequested();                           // "Open in editor": shownInterpreter() and shownBody()
    void resultsRequested(const QString &command);  // the selected job's command on every machine it was for
    // Stop, Pause or Resume on the selected jobs, those it can apply to: the console signs a job command for their machines.
    void controlRequested(fleet::JobControl::Op op, const QList<QJsonObject> &jobs);

protected:
    void changeEvent(QEvent *e) override;   // light <-> dark: tone colours are drawn again

private:
    void colourSource();
    void updateControls();
    QString machineText(const QString &id) const;
    QTableWidget *m_table;
    ScriptPane *m_script;
    OutputPane *m_output;
    void updateSigners();
    fleet::CommandKeys m_keys;
    QLabel *m_signers;
    QLabel *m_title, *m_sourceLabel, *m_meta, *m_note, *m_controlNote;
    QPushButton *m_stop, *m_pause, *m_resume, *m_edit, *m_results, *m_openKey;
    QHash<QString, QString> m_names;
    QJsonArray m_jobs;
    QString m_kept;
    QString m_interpreter;
    QByteArray m_body;
    fleet::Script m_shown;
    Source m_source = Source::None;
};

// Polls the server for the job list (all machines, or one) and the chosen job's script and output. Runs only while the page
// that shows it is visible.
class UPDRAFT_FLEET_UI_EXPORT JobsWatcher : public QObject {
    Q_OBJECT
public:
    static constexpr int kPollMs = 5000;
    JobsWatcher(QtFleetClient *client, JobsView *view, const SignedScripts *signedHere, QObject *parent = nullptr);
    void setActive(bool active);
    void setMachine(const QString &machine);   // "" = the whole fleet
    QString machine() const { return m_machine; }
    void refresh();

private:
    void fetchJobs();
    void again();   // the chosen job from its start
    void fetchScript();
    void fetchOutput();
    void choose(const QString &command, const QString &machine);

    QtFleetClient *m_client;
    JobsView *m_view;
    const SignedScripts *m_signed;
    LiveTimer m_timer;
    QString m_machine, m_command, m_jobMachine;
    qint64 m_after = 0;
    bool m_final = false, m_inFlight = false, m_active = false;
    int m_jobsGeneration = 0, m_generation = 0;   // answers for an earlier filter or job are dropped
};

} // namespace updraft::fleet_ui
