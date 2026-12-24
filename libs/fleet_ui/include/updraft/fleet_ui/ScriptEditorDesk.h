#pragma once
#include "updraft/fleet_ui/BackgroundJob.h"
#include "updraft/fleet_ui/ChecksModel.h"
#include "updraft/fleet_ui/CommandOutput.h"
#include "updraft/fleet_ui/ResultsBoard.h"
#include "updraft/fleet_ui/ScriptDesk.h"
#include "updraft/fleet_ui/ScriptSource.h"
#include "updraft/fleet_ui/TargetModel.h"

namespace updraft::fleet_ui {

// The Qt Quick script editor without its window: the script, who to run it on, what can be said about it and what came of
// it. It signs and sends nothing itself, it only asks ScriptDesk.
class UPDRAFT_FLEET_UI_EXPORT ScriptEditorDesk : public QObject, public ScriptDesk::Seat {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("made by EditorWindow")
    Q_PROPERTY(updraft::fleet_ui::ScriptSource *source READ source CONSTANT FINAL)
    Q_PROPERTY(updraft::fleet_ui::TargetModel *target READ target CONSTANT FINAL)
    Q_PROPERTY(int selection READ selection NOTIFY changed FINAL)                    // machines chosen in the console
    Q_PROPERTY(QString reach READ reach NOTIFY changed FINAL)                        // "" while nobody is chosen
    // Machines that can't get it, and why; "" for none. Nothing fills it yet.
    Q_PROPERTY(QString missed READ missed WRITE setMissed NOTIFY changed FINAL)
    Q_PROPERTY(bool canLeaveOut READ canLeaveOut WRITE setCanLeaveOut NOTIFY changed FINAL)   // its tick is shown only when it does something
    Q_PROPERTY(bool leaveOut READ leaveOut WRITE setLeaveOut NOTIFY changed FINAL)

    Q_PROPERTY(QString arguments READ arguments WRITE setArguments NOTIFY changed FINAL)
    Q_PROPERTY(QString argumentsProblem READ argumentsProblem NOTIFY changed FINAL)
    Q_PROPERTY(updraft::fleet_ui::ChecksModel *checks READ checks CONSTANT FINAL)
    Q_PROPERTY(QString limit READ limit WRITE setLimit NOTIFY changed FINAL)         // minutes, as typed
    Q_PROPERTY(QString limitProblem READ limitProblem NOTIFY changed FINAL)
    Q_PROPERTY(QStringList periods READ periods CONSTANT FINAL)
    Q_PROPERTY(int period READ period WRITE setPeriod NOTIFY changed FINAL)

    Q_PROPERTY(QString size READ size NOTIFY changed FINAL)                          // "1.2 of 48 KiB (3%)"
    Q_PROPERTY(int sizeTone READ sizeTone NOTIFY changed FINAL)
    Q_PROPERTY(updraft::fleet_ui::RowsModel *warnings READ warnings CONSTANT FINAL)  // text, line (in the script), end
    Q_PROPERTY(QString said READ said NOTIFY saidChanged FINAL)
    Q_PROPERTY(int saidTone READ saidTone NOTIFY saidChanged FINAL)

    Q_PROPERTY(QStringList tabs READ tabs NOTIFY changed FINAL)
    Q_PROPERTY(int tab READ tab WRITE setTab NOTIFY changed FINAL)
    Q_PROPERTY(updraft::fleet_ui::CommandOutput *live READ live CONSTANT FINAL)
    Q_PROPERTY(bool ran READ ran NOTIFY changed FINAL)                               // something was sent from here
    Q_PROPERTY(QString whyNotStop READ whyNotStop NOTIFY changed FINAL)
    Q_PROPERTY(QString whyNotStopAll READ whyNotStopAll NOTIFY changed FINAL)
    Q_PROPERTY(updraft::fleet_ui::ResultsBoard *board READ board CONSTANT FINAL)

    Q_PROPERTY(QString whyNotRun READ whyNotRun NOTIFY changed FINAL)
    Q_PROPERTY(QString again READ again NOTIFY changed FINAL)                        // where "Run again" would run it
    Q_PROPERTY(bool againAsks READ againAsks NOTIFY changed FINAL)
    Q_PROPERTY(QString whyNotAgain READ whyNotAgain NOTIFY changed FINAL)
    Q_PROPERTY(bool canStage READ canStage CONSTANT FINAL)
    Q_PROPERTY(QString whyNotStage READ whyNotStage NOTIFY changed FINAL)
public:
    enum Tab { Warnings, Live, Results };
    Q_ENUM(Tab)
    ScriptEditorDesk(ConsoleCore *core, const QString &draftsDir, QObject *parent = nullptr);

    // ScriptDesk::Seat
    void show(const QStringList &machines) override;
    void openText(const ScriptDesk::Text &text, const QStringList &machines) override;
    std::optional<ScriptRunRequest> request(QString *why) const override;
    void say(const QString &text, ui_style::Tone tone) override;
    void sent(const QString &command, const QString &where) override;

    ScriptSource *source() { return &m_source; }
    TargetModel *target() { return &m_target; }
    int selection() const { return int(m_selection.size()); }
    QString reach() const;
    QString missed() const { return m_missed; }
    void setMissed(const QString &text);
    bool leaveOut() const { return m_leaveOut; }
    void setLeaveOut(bool on);
    bool canLeaveOut() const { return m_canLeaveOut; }
    void setCanLeaveOut(bool can);

    QString arguments() const { return m_arguments; }
    void setArguments(const QString &text);
    QString argumentsProblem() const;
    ChecksModel *checks() { return &m_checks; }
    QString limit() const { return m_limit; }
    void setLimit(const QString &minutes);
    QString limitProblem() const;
    void setLimits(const fleet::Script &s);                                          // arguments, checks and time limit
    static QStringList periods() { return {tr("15 minutes"), tr("1 hour"), tr("24 hours"), tr("7 days")}; }
    int period() const { return m_period; }
    void setPeriod(int i);

    int fullness() const { return m_full; }                                          // percent of what fits into a command
    QString size() const;
    int sizeTone() const { return int(m_full > 100 ? ui_style::Tone::Danger : m_full > 85 ? ui_style::Tone::Warning : ui_style::Tone::Neutral); }
    RowsModel *warnings() { return &m_warnings; }
    QString said() const { return m_said; }
    int saidTone() const { return int(m_saidTone); }

    QStringList tabs() const;
    int tab() const { return m_tab; }
    void setTab(int tab);
    CommandOutput *live() { return &m_live; }
    bool ran() const { return !m_live.command().isEmpty(); }
    QString whyNotStop() const;
    QString whyNotStopAll() const;
    ResultsBoard *board() { return &m_board; }

    QString whyNotRun() const;
    QString again() const { return m_again; }
    bool againAsks() const { return desk()->againAsks(); }
    QString whyNotAgain() const;
    bool canStage() const { return desk()->canStage(); }
    QString whyNotStage() const;

    Q_INVOKABLE void look();                                                         // again at what is chosen in the console
    Q_INVOKABLE void useSelection();
    Q_INVOKABLE void run();
    Q_INVOKABLE void runAgain();
    Q_INVOKABLE void stage();
    Q_INVOKABLE void stop();
    Q_INVOKABLE void stopAll();
    Q_INVOKABLE void checkSyntax();
    Q_INVOKABLE void goToWarning(const QString &key);
    Q_INVOKABLE void dismiss() { say({}, ui_style::Tone::None); }
    void forget();                                                                   // someone else signs in: what came back goes

signals:
    void changed();
    void saidChanged();
    void shown();                                                                    // in front, please

private:
    ScriptDesk *desk() const;
    QString role() const;                                                            // why this person may not
    QString whyNotSend() const;                                                      // apart from who it is for
    void work();                                                                     // the size and the warnings, a moment after typing
    void measure();
    void fillWarnings();
    bool limitsInto(fleet::Script *s, QString *why) const;
    static bool running(const QJsonObject &result);
    ConsoleCore *m_core;
    ScriptSource m_source;
    TargetModel m_target;
    ChecksModel m_checks;
    CommandOutput m_live;
    ResultsBoard m_board;
    ResultsWatcher m_results;
    RowsModel m_warnings;
    QStringList m_selection;
    QString m_missed, m_arguments, m_limit, m_said, m_again;
    ui_style::Tone m_saidTone = ui_style::Tone::None;
    bool m_canLeaveOut = false, m_leaveOut = false;
    int m_period = 1, m_full = 0, m_tab = Warnings;
    qsizetype m_bytes = 0;
    QTimer m_soon;
    BackgroundJob m_checking;
};

} // namespace updraft::fleet_ui
