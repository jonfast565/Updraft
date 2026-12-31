// +--------------------------------------------------------------------------------------------------+
// | File:        ScriptDesk.h                                                                        |
// | Description: Runs what the script editor asks for: confirm once, build the command, hand it to   |
// |              the console's one way of approving and sending, and follow it.                      |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/console_core/Export.h"
#include "updraft/console_core/PushController.h"
#include "updraft/console_core/ScriptOrigin.h"
#include "updraft/console_core/ScriptReach.h"
#include "updraft/console_core/ScriptRunRequest.h"
#include "updraft/console_core/ScriptRuns.h"
#include "updraft/fleet_forms/PrivateScripts.h"
#include "updraft/rollout/Plan.h"
#include "updraft/rule_lang/RuleFix.h"
#include "updraft/script_text/ScriptWarning.h"
#include "updraft/ui_style/Theme.h"

#include <QPointer>

#include <memory>

namespace updraft::fleet_ui
{

// Runs what the script editor asks for: confirm once, build the command, hand it to the console's one way of approving
// and sending, and follow it. Which key is named here; it is read only there.
class UPDRAFT_CONSOLE_CORE_EXPORT ScriptDesk : public QObject
{
    Q_OBJECT
public:
    // What the desk uses of the console. `send` approves and sends every command, so a rule about signatures added
    // there (a second person's, say) holds for scripts too.
    struct Console
    {
        std::function<void(const fleet::Command& command, const keys::KeyRef& key, const PrivateScripts::To& to,
                           PushController::Done done)>
            send;
        std::function<void(const fleet::BuiltCommand& built, const QString& summary)>
            control; // stop: its own signature
        std::function<keys::KeyRef()> lastKey;
        std::function<void(const keys::KeyRef& key)> rememberKey;
        std::function<void(const rollout::Plan& plan, std::function<void()> saved)>
            stage; // empty: staging is not available
        std::function<void(const QString& text, ui_style::Tone tone)> notice;
        std::function<QStringList()> selectedMachines;
        std::function<void(const QString& command, const QString& name)>
            named{};                         // it was sent, and what its file is called
        PrivateScripts* privately = nullptr; // null: scripts can't be sent
        std::function<qint64()> lastSerial;  // empty: from the listed commands
    };

    struct Confirmation
    {
        enum class Answer
        {
            Cancel,
            Run,
            Stage
        } answer = Answer::Cancel;
        keys::KeyRef key;
        PrivateScripts::To to = {};
        std::optional<fleet::TaskSchedule> schedule; // null: now, once
    };

    // The one question before a run, which a window answers. Without one nothing is sent.
    struct Question
    {
        ScriptRunRequest request;
        ScriptReach reach;
        std::vector<fleet::ScriptWarning> warnings;
        bool canStage;
    };

    using AskRun = std::function<void(const Question& question, std::function<void(const Confirmation&)> answer)>;

    // A script that is not typed in the editor: what it is, and where it comes from, for the person to read before it
    // is run.
    struct Text
    {
        QString interpreter;
        QByteArray body;
        QString origin;
        fleet::Script limits; // its arguments, checks and time limit
    };

    // One open script. What it ran last is its own: Stop and Run again never reach what another one ran.
    class Seat
    {
    public:
        Seat() = default;
        Seat(const Seat&) = delete;
        Seat& operator=(const Seat&) = delete;
        virtual ~Seat() = default;
        virtual std::optional<ScriptRunRequest>
        request(QString* why) const = 0; // nullopt and *why when it can't be sent
        virtual void say(const QString& text, ui_style::Tone tone) = 0;
        virtual void sent(const QString& command, const QString& where) = 0; // "web01", "12 machines"
    private:
        friend class ScriptDesk;
        ScriptRuns m_runs;
        std::optional<PushTarget> m_target;
        QString m_command;
        PrivateScripts::To m_to; // as it was sent, for running it again
        std::shared_ptr<Seat> m_self
        {
            this,
            [](Seat*) {}
        }; // owns nothing: for who has to know whether it is still open
    };

    // The editor's window, with its open scripts.
    class Editor
    {
    public:
        virtual ~Editor() = default;
        virtual void show(const QStringList& machines) = 0; // in front; for these machines, if any are named
        virtual void openText(const Text& text, const QStringList& machines) = 0; // beside what is open
    };

    ScriptDesk(QtFleetClient* client, Console console, const QString& draftsDir, QObject* parent = nullptr);

    void setDraftsDir(const QString& dir) { m_draftsDir = dir; } // before the editor is first opened

    QString draftsDir() const { return m_draftsDir; }

    void setAskRun(AskRun ask) { m_askRun = std::move(ask); }

    void setEditor(std::function<Editor*()> editor)
    {
        m_editor = std::move(editor);
    } // makes it when it is first wanted

    void open(const QStringList& machines = {}); // the editor, with these machines chosen
    void openText(const Text& text, const QStringList& machines = {});
    static QString originOf(const QString& command, ScriptOrigin::Source source); // of one from the history
    // A rule's fix, as the server keeps it, for these machines.
    void openFix(const QString& rule, const fleet::RuleFix& fix, const QStringList& machines);
    void offer(const ScriptRunRequest& r); // the confirmation, for a script that is not in the editor

    QString lastCommand() const { return m_command; }

    // What the editor's buttons do.
    void run(Seat& seat, bool again);
    void stageThis(Seat& seat);
    void stop(const Seat& seat, bool everywhere, const QString& machine);

    static void ranOn(Seat& seat, const QJsonArray& machines)
    {
        seat.m_runs.results(seat.m_command, machines);
    } // as GET /admin/commands/<id>/machines has them

    QStringList selectedMachines() const
    {
        return m_console.selectedMachines ? m_console.selectedMachines() : QStringList();
    }

    bool againAsks(const Seat& seat) const; // whether run(true) would, as the script is now

    bool canStage() const { return bool(m_console.stage); }

private:
    using From = std::weak_ptr<Seat>; // the open script a run is from: none for one that is not in the editor

    bool atOnce(const Seat& seat, const ScriptRunRequest& r) const
    {
        return seat.m_runs.mayRunAgain(r) && !m_console.lastKey().none();
    }

    void say(const From& from, const QString& text, ui_style::Tone tone);
    void ask(const From& from, const ScriptRunRequest& r);
    void answered(const From& from, const ScriptRunRequest& r, const Confirmation& c);
    void send(const From& from, const ScriptRunRequest& r, const keys::KeyRef& key, const PrivateScripts::To& to);
    void sent(const From& from, const ScriptRunRequest& r, const QString& command, const PrivateScripts::To& to);
    void stage(const From& from, const ScriptRunRequest& r);
    qint64 nextFloor() const;

    QtFleetClient* m_client;
    Console m_console;
    QString m_draftsDir;
    AskRun m_askRun;
    std::function<Editor*()> m_editor;
    QString m_command;   // the last one sent, from whichever script
    qint64 m_serial = 0; // its serial: the next is above it even before the server's list says so
    bool m_sending = false;
};

} // namespace updraft::fleet_ui
