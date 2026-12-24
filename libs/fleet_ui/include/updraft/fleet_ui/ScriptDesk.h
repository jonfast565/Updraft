#pragma once
#include "updraft/fleet/ComplianceRule.h"
#include "updraft/fleet_ui/JobsView.h"
#include "updraft/fleet_ui/PushController.h"
#include "updraft/fleet_ui/ScriptEditorWindow.h"
#include "updraft/rollout/Plan.h"
#include "updraft/ui_style/Theme.h"

#include <QPointer>

namespace updraft::fleet_ui {

// Runs what the script editor asks for: confirm once, build the command, hand it to the console's one way of signing and
// sending, and follow it. Which key is named here; it is read only there.
class UPDRAFT_FLEET_UI_EXPORT ScriptDesk : public QObject {
    Q_OBJECT
public:
    // What the desk uses of the console. `send` signs and sends every command, so a rule about signatures added there
    // (a second person's, say) holds for scripts too.
    struct Console {
        std::function<void(const fleet::Command &command, const keys::KeyRef &key, bool encrypt, PushController::Done done)> send;
        std::function<void(const fleet::BuiltCommand &built, const QString &summary)> control;   // stop: its own signature
        std::function<keys::KeyRef()> lastKey;
        std::function<void(const keys::KeyRef &key)> rememberKey;
        std::function<void(const rollout::Plan &plan, std::function<void()> saved)> stage;                                    // empty: staging is not available
        std::function<void(const QString &text, ui_style::Tone tone)> notice;
        std::function<QStringList()> selectedMachines;
        PrivateScripts *privately = nullptr;                                                     // null: scripts are only signed
        std::function<qint64()> lastSerial;                                                      // empty: from the listed commands
    };
    struct Confirmation {
        enum class Answer { Cancel, Run, Stage } answer = Answer::Cancel;
        keys::KeyRef key;
        bool encrypt = false;
    };
    // Shows ScriptRunDialog; tests answer for the person.
    using Confirm = std::function<Confirmation(const ScriptRunRequest &r, const ScriptReach &reach, const std::vector<fleet::ScriptWarning> &warnings)>;

    ScriptDesk(QtFleetClient *client, Console console, const QString &draftsDir, QObject *parent = nullptr);
    ~ScriptDesk() override;
    void setDraftsDir(const QString &dir) { m_draftsDir = dir; }   // before the editor is first opened
    void setConfirm(Confirm c) { m_confirm = std::move(c); }
    ScriptEditorWindow *window();                  // made when first needed
    void open(const QStringList &machines = {});   // the editor, with these machines chosen
    // A script that is not typed there: what it is, and where it comes from, for the person to read before it is run.
    struct Text {
        QString interpreter;
        QByteArray body;
        QString origin;
        fleet::Script limits;                      // its arguments, checks and time limit
    };
    void openText(const Text &text, const QStringList &machines = {});
    static QString originOf(const QString &command, JobsView::Source source);   // of one from the history
    void openFromHistory(const JobsView *view);    // the shown script, with whether its text is verified
    // A rule's fix, as the server keeps it, for these machines.
    void openFix(const QString &rule, const fleet::RuleFix &fix, const QStringList &machines);
    void offer(const ScriptRunRequest &r);         // the confirmation, for a script that is not in the editor
    QString lastCommand() const { return m_command; }

private:
    void run(bool again);
    void ask(const ScriptRunRequest &r);
    void send(const ScriptRunRequest &r, const keys::KeyRef &key, bool encrypt);
    void sent(const ScriptRunRequest &r, const QString &command);
    void stage(const ScriptRunRequest &r);
    void stop(bool everywhere);
    void refreshMachines();
    qint64 nextFloor() const;

    QtFleetClient *m_client;
    Console m_console;
    QString m_draftsDir;
    Confirm m_confirm;
    QPointer<ScriptEditorWindow> m_window;
    ScriptOutputWatcher *m_live = nullptr;
    ResultsWatcher *m_results = nullptr;
    ScriptRuns m_runs;
    std::optional<PushTarget> m_lastTarget;
    QString m_command;       // the last one sent from here
    qint64 m_serial = 0;     // its serial: the next is above it even before the server's list says so
    bool m_sending = false, m_encrypt = false;   // m_encrypt: as the last one was sent, for running it again
};

} // namespace updraft::fleet_ui
