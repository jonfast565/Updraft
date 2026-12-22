#pragma once
#include "updraft/fleet_ui/LiveTimer.h"
#include "updraft/fleet_ui/Export.h"
#include "updraft/fleet_ui/QtFleetClient.h"
#include "updraft/results/Collector.h"
#include "updraft/results/ResultFile.h"

#include <QCheckBox>
#include <QComboBox>
#include <QLabel>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QTableWidget>
#include <QTabWidget>
#include <QTimer>
#include <QWidget>

#include <atomic>
#include <functional>
#include <thread>

namespace updraft::fleet_ui {

// One piece of work at a time away from the GUI thread. The job returns what to do with its answer, which runs on the GUI
// thread; starting another, or the end of the owner, cancels it.
class UPDRAFT_FLEET_UI_EXPORT BackgroundJob : public QObject {
    Q_OBJECT
public:
    using Finish = std::function<void()>;
    using Job = std::function<Finish(const std::atomic<bool> &cancelled)>;
    explicit BackgroundJob(QObject *parent = nullptr) : QObject(parent) {}
    ~BackgroundJob() override { cancel(); }
    void start(Job job);
    void cancel();

private:
    std::thread m_thread;
    std::atomic<bool> m_cancelled{false};
    int m_generation = 0;
};

// The combined results of a push, several pushes or a staged rollout: a summary, the machines grouped by what they came to,
// each machine with its output, and a table when every machine gave one value. A view only: ResultsWatcher feeds it. All
// text in it comes from machines, so it is shown as plain text without control characters.
class UPDRAFT_FLEET_UI_EXPORT ResultsView : public QWidget {
    Q_OBJECT
public:
    enum Tab { SummaryTab, GroupsTab, MachinesTab, TableTab };
    static constexpr std::size_t kMaxShown = 1024 * 1024;   // of one text; the whole of it can be saved

    explicit ResultsView(QWidget *parent = nullptr);
    void setReport(const results::Report &report, std::shared_ptr<const results::TextStore> texts, const QString &problem);
    void clear(const QString &why);
    void onlyMachines(const QStringList &ids);       // empty = every machine of the push
    const results::Report &report() const { return m_report; }
    const std::vector<results::Group> &groups() const { return m_groups; }
    std::vector<std::size_t> visibleRows() const { return m_which; }
    results::IgnoreRules ignore() const;
    // The rows shown now, to `path`, readable only by its owner; the answer comes in saved().
    void save(const QString &path, results::ResultFile::Format format);
    QString text() const;                            // what Copy puts on the clipboard

    QLabel *title() const { return m_title; }
    QLabel *progress() const { return m_progress; }
    QLabel *note() const { return m_note; }
    QTabWidget *tabs() const { return m_tabs; }
    QLineEdit *search() const { return m_search; }
    QComboBox *outcomeFilter() const { return m_outcome; }
    QComboBox *ringFilter() const { return m_ring; }
    QCheckBox *blanksBox() const { return m_blanks; }
    QCheckBox *namesBox() const { return m_names; }
    QLineEdit *valuesEdit() const { return m_values; }
    QPlainTextEdit *summaryText() const { return m_summary; }
    QTableWidget *groupTable() const { return m_groupTable; }
    QPlainTextEdit *groupText() const { return m_groupText; }
    QComboBox *groupMachine() const { return m_groupMachine; }
    QCheckBox *differenceBox() const { return m_difference; }
    QTableWidget *machineTable() const { return m_machineTable; }
    QPlainTextEdit *machineText() const { return m_machineText; }
    QTableWidget *valueTable() const { return m_valueTable; }
    QPushButton *copyButton() const { return m_copy; }
    QPushButton *saveButton() const { return m_save; }
    QPushButton *openKeyButton() const { return m_openKey; }
    bool working() const { return m_working; }

signals:
    void saved(bool ok, const QString &message);
    void keyRequested();

protected:
    void changeEvent(QEvent *e) override;

private:
    void work();          // filters, groups and the table again, off the GUI thread
    void render();
    void showSummary();
    void showGroups();
    void showMachines();
    void showValues();
    void showGroup();
    void showGroupText();
    void showMachine();
    void askSave();
    int ring() const { return m_ring->currentData().toInt(); }
    QString outputOf(const results::Row &row) const;
    QString shown(const std::string &key) const;
    std::vector<std::size_t> candidates() const;     // by outcome, ring and machine; the search is the job's part
    static QTableWidget *table(const QStringList &columns, const QString &name);
    static QPlainTextEdit *pane(const QString &name);

    results::Report m_report, m_incoming;            // what is shown, and what replaces it once it is grouped
    std::shared_ptr<const results::TextStore> m_texts;
    QStringList m_only;
    std::vector<std::size_t> m_which;
    std::vector<results::Group> m_groups;
    std::optional<results::ValueTable> m_table;
    bool m_working = false;
    BackgroundJob m_job{this}, m_saving{this};
    QTimer m_soon;                                   // a report changes with every machine's output: once is enough
    QLabel *m_title, *m_progress, *m_note, *m_groupNames;
    QTabWidget *m_tabs;
    QLineEdit *m_search, *m_values;
    QComboBox *m_outcome, *m_ring, *m_groupMachine;
    QCheckBox *m_blanks, *m_names, *m_difference;
    QPlainTextEdit *m_summary, *m_groupText, *m_machineText;
    QTableWidget *m_groupTable, *m_machineTable, *m_valueTable;
    QPushButton *m_copy, *m_save, *m_openKey;
};

// Asks the server for the results of one set of commands, or of a staged rollout, until every machine has finished, and
// shows them. A rollout's plan is read again each time, so a ring signed meanwhile is in.
class UPDRAFT_FLEET_UI_EXPORT ResultsWatcher : public QObject {
    Q_OBJECT
public:
    static constexpr int kPollMs = 3000;
    using Plan = std::function<std::optional<rollout::Plan>()>;
    ResultsWatcher(QtFleetClient *client, ResultsView *view, QObject *parent = nullptr);
    void watch(const QStringList &commands);          // empty stops
    void watchRollout(Plan plan);
    const results::Report *report() const { return m_collector ? &m_collector->report() : nullptr; }
    static results::Collector::Get requests(QtFleetClient *client);

private:
    void begin(results::Collector::Request r);
    void round();
    QtFleetClient *m_client;
    ResultsView *m_view;
    Plan m_plan;
    std::int64_t m_revision = 0;
    std::unique_ptr<results::Collector> m_collector;
    LiveTimer m_timer;
};

// The view in a window of its own.
class UPDRAFT_FLEET_UI_EXPORT ResultsWindow : public QWidget {
    Q_OBJECT
public:
    explicit ResultsWindow(QtFleetClient *client, QWidget *parent = nullptr);
    ResultsView *view() const { return m_view; }
    ResultsWatcher *watcher() const { return m_watcher; }

protected:
    void changeEvent(QEvent *e) override;

private:
    ResultsView *m_view;
    ResultsWatcher *m_watcher;
};

} // namespace updraft::fleet_ui
