// +--------------------------------------------------------------------------------------------------+
// | File:        SchedulesDesk.h                                                                     |
// | Description: The scripts that run by themselves (GET /admin/schedules): when, where, how they    |
// |              went, and pausing, resuming or stopping them on all of their machines or on those   |
// |              that are ticked.                                                                    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/fleet/TaskSchedule.h"
#include "updraft/fleet_forms/LiveTimer.h"
#include "updraft/fleet_forms/OutputFeed.h"
#include "updraft/fleet_ui/CommandsDesk.h"
#include "updraft/fleet_ui/Export.h"

#include <QSet>

namespace updraft::fleet_ui
{

// The scripts that run by themselves (GET /admin/schedules): when, where, how they went, and pausing, resuming or
// stopping them on all of their machines or on those that are ticked. It asks the server only while it is on screen.
class UPDRAFT_FLEET_UI_EXPORT SchedulesDesk : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("made by RolloutsDesk")
    Q_PROPERTY(updraft::quick_style::RowsModel* list READ list CONSTANT FINAL) // text, line, tone, when: the next run
    Q_PROPERTY(int state READ state NOTIFY changed FINAL)
    Q_PROPERTY(QString emptyTitle READ emptyTitle NOTIFY changed FINAL) // in place of the rows
    Q_PROPERTY(QString emptyWords READ emptyWords NOTIFY changed FINAL)
    Q_PROPERTY(QString stale READ stale NOTIFY changed FINAL)
    Q_PROPERTY(QString search READ search WRITE setSearch NOTIFY changed FINAL)
    Q_PROPERTY(bool searching READ searching NOTIFY changed FINAL)        // there is something to search
    Q_PROPERTY(bool ended READ ended WRITE setEnded NOTIFY changed FINAL) // those that have ended too
    Q_PROPERTY(QString chosen READ chosen WRITE choose NOTIFY changed FINAL)
    Q_PROPERTY(QString title READ title NOTIFY changed FINAL)
    Q_PROPERTY(QString status READ status NOTIFY changed FINAL)
    Q_PROPERTY(int tone READ tone NOTIFY changed FINAL)
    Q_PROPERTY(QString caution READ caution NOTIFY changed FINAL)
    Q_PROPERTY(updraft::quick_style::RowsModel* facts READ facts CONSTANT FINAL) // name, value
    Q_PROPERTY(QVariantList acts READ acts NOTIFY changed FINAL) // [{op, text, on, why}]: pause, resume, stop
    Q_PROPERTY(QString note READ note NOTIFY changed FINAL)      // why not, or whom they don't reach
    Q_PROPERTY(QString whyNot READ whyNot NOTIFY changed FINAL)  // the role doesn't allow it
    Q_PROPERTY(QStringList tabs READ tabs NOTIFY changed FINAL)
    Q_PROPERTY(int tab READ tab WRITE setTab NOTIFY changed FINAL)
    Q_PROPERTY(updraft::quick_style::RowsModel* runs READ runs CONSTANT FINAL) // text, line, tone, when
    Q_PROPERTY(QString run READ run WRITE chooseRun NOTIFY changed FINAL)
    Q_PROPERTY(QString about READ about NOTIFY changed FINAL) // of that run: exit code, checks, approvers
    Q_PROPERTY(updraft::fleet_ui::OutputFeed* feed READ feed CONSTANT FINAL)
    Q_PROPERTY(updraft::quick_style::RowsModel* machines READ machines CONSTANT FINAL) // text, line, tone, marked
    Q_PROPERTY(QString blank READ blank NOTIFY changed FINAL) // in place of the runs or the machines
public:
    enum State
    {
        Shown,
        Loading,
        Empty,
        NoMatch,
        Failed
    };
    Q_ENUM(State)

    enum Tab
    {
        Runs,
        Machines
    };
    Q_ENUM(Tab)
    static constexpr int kPollMs = 5000;
    explicit SchedulesDesk(ConsoleCore* core, QObject* parent = nullptr);
    void setShown(bool on);
    void empty();                 // somebody else signs in: nothing of it stays
    void open(const QString& id); // from its command, whether or not it has ended

    static CommandsDesk::State stateOf(const QJsonObject& schedule);

    RowsModel* list() { return &m_list; }

    int state() const;
    QString emptyTitle() const;
    QString emptyWords() const;
    QString stale() const;

    QString search() const { return m_search; }

    void setSearch(const QString& s);

    bool searching() const { return !m_search.isEmpty() || m_list.count() > 0; }

    bool ended() const { return m_withEnded; }

    void setEnded(bool on);

    QString chosen() const { return m_chosen; }

    void choose(const QString& id);

    QString title() const { return one().value(u"name").toString(); }

    QString status() const { return m_chosen.isEmpty() ? QString() : stateOf(one()).text; }

    int tone() const { return m_chosen.isEmpty() ? int(ui_style::Tone::Neutral) : int(stateOf(one()).tone); }

    QString caution() const;

    RowsModel* facts() { return &m_facts; }

    QVariantList acts() const;
    QString note() const;
    QString whyNot() const;
    QStringList tabs() const;

    int tab() const { return m_tab; }

    void setTab(int tab);

    RowsModel* runs() { return &m_runs; }

    QString run() const { return m_run; }

    void chooseRun(const QString& key);
    QString about() const;

    OutputFeed* feed() { return &m_feed; }

    RowsModel* machines() { return &m_machines; }

    QString blank() const;

    Q_INVOKABLE void act(int op);
    Q_INVOKABLE void toggle(const QString& machine);
    Q_INVOKABLE void toggleAll();
    Q_INVOKABLE void sendAgain();

    Q_INVOKABLE void retry() { poll(); }

signals:
    void changed();

private:
    struct Read
    {
        fleet::TaskSchedule times;
        base::TimePoint issued;
    };

    struct Answer
    {
        QJsonArray rows;
        bool known = false;
    };

    static QString shortly(const QDateTime& t);
    static QString shortly(const QString& iso);

    void watch();
    void poll();
    void fetchList(bool ended);
    void takeList(bool ended, int status, const QJsonObject& body);
    void fetchChosen();
    void rebuild();
    void rebuildChosen();
    void putRow(const QJsonObject& schedule, QList<QVariantMap>* rows) const;
    void putFacts();
    void putRuns();
    void putMachines();
    void forgetChosen();
    QJsonObject one() const;
    static std::optional<QJsonObject> withId(const QJsonArray& schedules, const QString& id);
    QJsonObject runOf(const QString& key) const;
    QList<QJsonObject> jobs() const; // on the ticked machines, or on all, as JobControls takes them
    const std::optional<Read>& timesOf(const QJsonObject& schedule) const; // nullopt: this console can't read it
    QString wordsOf(const QJsonObject& schedule) const;
    QString nextOf(const QJsonObject& schedule) const;
    QString nameOf(const QString& machine) const;
    static QString problemOf(int status, const QJsonObject& body);

    ConsoleCore* m_core;
    LiveTimer m_timer;
    OutputFeed m_feed;
    RowsModel m_list;
    RowsModel m_facts;
    RowsModel m_runs;
    RowsModel m_machines;
    mutable QHash<QString, std::optional<Read>> m_times; // each is worked out once
    Answer m_active;
    Answer m_over;
    QJsonArray m_runRows;
    QJsonArray m_machineRows;
    QSet<QString> m_marked;
    QString m_search;
    QString m_chosen;
    QString m_run;
    QString m_problem;
    QString m_detailProblem;
    QDateTime m_asOf;
    bool m_onScreen = false;
    bool m_withEnded = false;
    bool m_detailKnown = false;
    int m_tab = Runs;
    int m_round = 0;
    int m_detailRound = 0;
};

} // namespace updraft::fleet_ui
