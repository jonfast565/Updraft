#pragma once
#include "updraft/fleet_ui/Export.h"
#include "updraft/fleet_ui/OutputPane.h"
#include "updraft/fleet_ui/QtFleetClient.h"
#include "updraft/fleet_ui/ScriptHighlighter.h"

#include <QHash>
#include <QJsonArray>
#include <QJsonObject>
#include <QLabel>
#include <QPlainTextEdit>
#include <QTableWidget>
#include <QTimer>
#include <QWidget>
#include <optional>

namespace updraft::fleet_ui {

// The scripts this console signed and sent in this session, by command id: the one text the console can vouch for, because
// it is the text it signed. Everything else it shows comes from the (untrusted) server.
class UPDRAFT_FLEET_UI_EXPORT SignedScripts {
public:
    struct Entry {
        QString interpreter, body;
    };
    void remember(const QString &command, const QString &interpreter, const QString &body) { m_entries.insert(command, {interpreter, body}); }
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
    // GET /admin/commands/<id>/script, with what this console signed (if it did) to compare it against.
    void showScript(const QJsonObject &answer, const std::optional<SignedScripts::Entry> &signedHere);
    void clearDetail();
    void appendOutput(const QJsonArray &chunks) { m_output->append(chunks); }
    void setOutputState(bool final, bool truncated);
    QJsonObject selectedJob() const;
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
    QLabel *meta() const { return m_meta; }
    QLabel *note() const { return m_note; }

signals:
    void jobSelected(const QString &command, const QString &machine);   // both empty when nothing is selected

protected:
    void changeEvent(QEvent *e) override;   // light <-> dark: tone colours are drawn again

private:
    void colourSource();
    QString machineText(const QString &id) const;
    QTableWidget *m_table;
    ScriptPane *m_script;
    OutputPane *m_output;
    QLabel *m_title, *m_sourceLabel, *m_meta, *m_note;
    QHash<QString, QString> m_names;
    QJsonArray m_jobs;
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
    void fetchScript();
    void fetchOutput();
    void choose(const QString &command, const QString &machine);

    QtFleetClient *m_client;
    JobsView *m_view;
    const SignedScripts *m_signed;
    QTimer m_timer;
    QString m_machine, m_command, m_jobMachine;
    qint64 m_after = 0;
    bool m_final = false, m_inFlight = false, m_active = false;
    int m_jobsGeneration = 0, m_generation = 0;   // answers for an earlier filter or job are dropped
};

} // namespace updraft::fleet_ui
