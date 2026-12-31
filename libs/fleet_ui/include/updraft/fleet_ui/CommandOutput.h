// +--------------------------------------------------------------------------------------------------+
// | File:        CommandOutput.h                                                                     |
// | Description: How one command went on each of its machines, and what the chosen one printed, for  |
// |              as long as it is looked at.                                                         |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/fleet_forms/LiveTimer.h"
#include "updraft/fleet_forms/OutputFeed.h"
#include "updraft/fleet_forms/RowsModel.h"
#include "updraft/fleet_ui/Export.h"
#include "updraft/ui_style/Theme.h"

namespace updraft::fleet_ui
{

class ConsoleCore;

// How one command went on each of its machines, and what the chosen one printed, for as long as it is looked at. Of a
// schedule it shows the latest runs instead, once there are any: the command itself prints nothing.
class UPDRAFT_FLEET_UI_EXPORT CommandOutput : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("made by the desk of a page")
    Q_PROPERTY(updraft::quick_style::RowsModel* machines READ machines CONSTANT FINAL) // text, line, tone, when
    Q_PROPERTY(QString heading READ heading NOTIFY changed FINAL)                      // over them, when they are runs
    Q_PROPERTY(QString chosen READ chosen WRITE choose NOTIFY changed FINAL)
    Q_PROPERTY(updraft::fleet_ui::OutputFeed* feed READ feed CONSTANT FINAL)
    Q_PROPERTY(QString about READ about NOTIFY changed FINAL) // of the chosen one: exit code, checks, approvers
    Q_PROPERTY(int state READ state NOTIFY changed FINAL)
    Q_PROPERTY(QString title READ title NOTIFY changed FINAL) // in place of the machines
    Q_PROPERTY(QString words READ words NOTIFY changed FINAL)
public:
    enum State
    {
        Shown,
        Loading,
        Empty,
        Failed
    };
    Q_ENUM(State)
    static constexpr int kPollMs = 3000;
    explicit CommandOutput(ConsoleCore* core, QObject* parent = nullptr);
    static constexpr int kMostResults = 200;                    // the server sends no more (CommandQueue::kMaxJobs)
    static constexpr int kRuns = 5;                             // of a schedule, on all of their machines
    void watch(const QString& command, bool scheduled = false); // "" stops

    QString command() const { return m_command; }

    QJsonArray results() const { return m_results; } // GET /admin/commands/<id>/machines

    static bool has(const QString& action); // a command that leaves something to read
    static ui_style::Tone toneOf(const QJsonObject& result);
    static QString aboutText(const QJsonObject& result, const Trust& trust);

    RowsModel* machines() { return &m_machines; }

    QString heading() const;

    QString chosen() const { return m_chosen; }

    void choose(const QString& key);

    OutputFeed* feed() { return &m_feed; }

    QString about() const;
    int state() const;
    QString title() const;
    QString words() const;

    Q_INVOKABLE void retry() { poll(); }

signals:
    void changed();

private:
    QJsonObject result() const;
    void poll();
    void take(int status, const QJsonObject& body);
    void takeRuns(int status, const QJsonObject& body);

    const QJsonArray& shown() const { return m_runs.isEmpty() ? m_results : m_runs; }

    static QString keyOf(const QJsonValue& result); // the machine, of a run also which
    static QString startOf(const QJsonValue& run);
    static QString problemOf(int status, const QJsonObject& body);
    void rebuild();

    ConsoleCore* m_core;
    LiveTimer m_timer;
    OutputFeed m_feed;
    RowsModel m_machines;
    QString m_command;
    QString m_chosen;
    QString m_problem;
    QString m_runsProblem;
    QString m_removed;
    QJsonArray m_results;
    QJsonArray m_runs;
    bool m_known = false;
    bool m_scheduled = false;
    bool m_runsKnown = false;
    bool m_cut = false;
    int m_generation = 0;
};

} // namespace updraft::fleet_ui
