// +--------------------------------------------------------------------------------------------------+
// | File:        ConsoleDesk.h                                                                       |
// | Description: What the console's window shows, without the window: where one is, who is signed    |
// |              in, how the server is, one message at a time, and the pages.                        |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/catalog_ui/SoftwareDesk.h"
#include "updraft/console_core/ConsoleCore.h"
#include "updraft/fleet_forms/PlanForm.h"
#include "updraft/fleet_forms/QtFleetClient.h"
#include "updraft/fleet_ui/ActivityDesk.h"
#include "updraft/fleet_ui/AlertsDesk.h"
#include "updraft/fleet_ui/CertificateKeeper.h"
#include "updraft/fleet_ui/ComplianceDesk.h"
#include "updraft/fleet_ui/ConfirmDesk.h"
#include "updraft/fleet_ui/Export.h"
#include "updraft/fleet_ui/FilesDesk.h"
#include "updraft/fleet_ui/HelpBoard.h"
#include "updraft/fleet_ui/MachinesDesk.h"
#include "updraft/fleet_ui/MachineSettingsDesk.h"
#include "updraft/fleet_ui/OverviewModel.h"
#include "updraft/fleet_ui/RolloutsDesk.h"
#include "updraft/fleet_ui/RunReview.h"
#include "updraft/fleet_ui/ScriptsDesk.h"
#include "updraft/fleet_ui/SendDesk.h"
#include "updraft/fleet_ui/ServersDesk.h"
#include "updraft/fleet_ui/SettingsDesk.h"
#include "updraft/fleet_ui/SetupSteps.h"
#include "updraft/fleet_ui/SignInModel.h"
#include "updraft/packager_ui/PackagerDesk.h"
#include "updraft/people_ui/AccessKeysDesk.h"
#include "updraft/people_ui/AccountsDesk.h"
#include "updraft/people_ui/JoiningDesk.h"
#include "updraft/people_ui/KeysDesk.h"
#include "updraft/people_ui/MyAccountDesk.h"
#include "updraft/people_ui/NewFleetDesk.h"
#include "updraft/people_ui/SavedRoot.h"
#include "updraft/session_ui/ApproveDesk.h"
#include "updraft/session_ui/SessionWindows.h"
#include "updraft/session_ui/SureDesk.h"

namespace updraft::fleet_ui
{

// What the console's window shows, without the window: where one is, who is signed in, how the server is, one message
// at a time, and the pages.
class UPDRAFT_FLEET_UI_EXPORT ConsoleDesk : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("made by FleetWindow")
    Q_PROPERTY(updraft::fleet_ui::SignInModel* signIn READ signIn CONSTANT FINAL)
    Q_PROPERTY(updraft::fleet_ui::ServersDesk* servers READ servers CONSTANT FINAL)
    Q_PROPERTY(updraft::fleet_ui::OverviewModel* overview READ overview CONSTANT FINAL)
    Q_PROPERTY(updraft::fleet_ui::SavedRoot* savedRoot READ savedRoot CONSTANT FINAL)
    Q_PROPERTY(updraft::fleet_ui::AlertsDesk* alerts READ alerts CONSTANT FINAL)
    Q_PROPERTY(updraft::fleet_ui::HelpBoard* help READ help CONSTANT FINAL)
    Q_PROPERTY(updraft::fleet_ui::MachinesDesk* machines READ machines CONSTANT FINAL)
    Q_PROPERTY(updraft::fleet_ui::JoiningDesk* joining READ joining CONSTANT FINAL)
    Q_PROPERTY(updraft::fleet_ui::MachineSettingsDesk* machineSettings READ machineSettings CONSTANT FINAL)
    Q_PROPERTY(
        int machinesView READ machinesView WRITE setMachinesView NOTIFY placeChanged FINAL) // of the Machines page
    Q_PROPERTY(updraft::fleet_ui::SendDesk* sending READ sending CONSTANT FINAL)
    Q_PROPERTY(updraft::fleet_ui::RolloutsDesk* rollouts READ rollouts CONSTANT FINAL)
    Q_PROPERTY(updraft::fleet_ui::ActivityDesk* activity READ activity CONSTANT FINAL)
    Q_PROPERTY(updraft::fleet_ui::AccountsDesk* accounts READ accounts CONSTANT FINAL)
    Q_PROPERTY(updraft::fleet_ui::MyAccountDesk* me READ me CONSTANT FINAL)
    Q_PROPERTY(updraft::fleet_ui::AccessKeysDesk* accessKeys READ accessKeys CONSTANT FINAL)
    Q_PROPERTY(updraft::fleet_ui::KeysDesk* keys READ keys CONSTANT FINAL)
    Q_PROPERTY(updraft::fleet_ui::NewFleetDesk* newFleet READ newFleet CONSTANT FINAL)
    Q_PROPERTY(updraft::fleet_ui::ComplianceDesk* compliance READ compliance CONSTANT FINAL)
    Q_PROPERTY(updraft::fleet_ui::SoftwareDesk* software READ software CONSTANT FINAL)
    Q_PROPERTY(updraft::packager_ui::PackagerDesk* packager READ packager CONSTANT FINAL)
    Q_PROPERTY(
        bool adding READ adding WRITE setAdding NOTIFY placeChanged FINAL) // the packager is open on the Software page
    Q_PROPERTY(updraft::fleet_ui::ScriptsDesk* scripts READ scripts CONSTANT FINAL)
    Q_PROPERTY(updraft::fleet_ui::SettingsDesk* settings READ settings CONSTANT FINAL)
    Q_PROPERTY(updraft::fleet_ui::FilesDesk* files READ files CONSTANT FINAL) // what a machine sent back
    Q_PROPERTY(updraft::fleet_ui::PlanForm* plan READ plan CONSTANT FINAL)
    Q_PROPERTY(updraft::fleet_ui::ApproveDesk* approving READ approving CONSTANT
                   FINAL) // the one question before a key approves
    Q_PROPERTY(updraft::fleet_ui::ConfirmDesk* confirm READ confirm CONSTANT FINAL)
    Q_PROPERTY(updraft::fleet_ui::SureDesk* sure READ sure CONSTANT FINAL)
    Q_PROPERTY(updraft::fleet_ui::RunReview* review READ review CONSTANT FINAL) // the one before a script is approved
    Q_PROPERTY(
        bool inEditor READ inEditor NOTIFY inEditorChanged FINAL) // the script editor is used: it asks the questions
    Q_PROPERTY(int place READ place WRITE setPlace NOTIFY placeChanged FINAL)
    Q_PROPERTY(QString signInWords READ signInWords NOTIFY placeChanged FINAL) // on a page that has nothing to show yet
    Q_PROPERTY(updraft::fleet_ui::SetupSteps* steps READ steps CONSTANT FINAL) // until the fleet is of use
    Q_PROPERTY(bool admin READ admin NOTIFY changed FINAL)                     // a person who is one: Accounts is there
    Q_PROPERTY(bool configured READ configured NOTIFY changed FINAL)           // it has a server and someone to ask as
    Q_PROPERTY(bool person READ person NOTIFY changed FINAL)
    Q_PROPERTY(QString account READ account NOTIFY changed FINAL) // "alice · operator", "Not signed in"
    Q_PROPERTY(QString server READ server NOTIFY changed FINAL)
    Q_PROPERTY(QString connection READ connection NOTIFY changed FINAL)
    Q_PROPERTY(int connectionTone READ connectionTone NOTIFY changed FINAL)
    Q_PROPERTY(QString line READ line NOTIFY changed FINAL) // how changes get here
    Q_PROPERTY(QString updated READ updated NOTIFY changed FINAL)
    Q_PROPERTY(QString message READ message NOTIFY messageChanged FINAL)
    Q_PROPERTY(int messageTone READ messageTone NOTIFY messageChanged FINAL)
    Q_PROPERTY(QString messageAction READ messageAction NOTIFY messageChanged FINAL)
public:
    enum Place
    {
        Overview,
        Machines,
        Software,
        Rollouts,
        Scripts,
        Compliance,
        Activity,
        Settings,
        Accounts,
        Keys,
        PlaceCount
    };
    Q_ENUM(Place)

    enum MachinesView
    {
        AllMachines,
        JoiningMachines,
        SettingsOfMachines
    };
    Q_ENUM(MachinesView)
    explicit ConsoleDesk(ConsoleCore* core, QObject* parent = nullptr);

    ConsoleCore* core() const { return m_core; }

    SignInModel* signIn() { return &m_signIn; }

    ServersDesk* servers() { return &m_servers; }

    OverviewModel* overview() { return &m_overview; }

    SavedRoot* savedRoot() { return &m_savedRoot; }

    AlertsDesk* alerts() { return &m_alerts; }

    HelpBoard* help() { return &m_help; }

    MachinesDesk* machines() { return &m_machines; }

    JoiningDesk* joining() { return &m_joining; }

    MachineSettingsDesk* machineSettings() { return &m_machineSettings; }

    int machinesView() const { return m_machinesView; }

    void setMachinesView(int view);

    SendDesk* sending() { return &m_sending; }

    RolloutsDesk* rollouts() { return &m_rollouts; }

    ActivityDesk* activity() { return &m_activity; }

    AccountsDesk* accounts() { return &m_accounts; }

    MyAccountDesk* me() { return &m_me; }

    AccessKeysDesk* accessKeys() { return &m_accessKeys; }

    KeysDesk* keys() { return &m_keys; }

    NewFleetDesk* newFleet() { return &m_newFleet; }

    CertificateKeeper* certificates() { return &m_certificates; }

    ComplianceDesk* compliance() { return &m_compliance; }

    SoftwareDesk* software() { return &m_software; }

    packager_ui::PackagerDesk* packager() { return &m_packager; } // works on this computer, without a server

    bool adding() const { return m_place == Software && m_adding; }

    void setAdding(bool on);

    PlanForm* plan() { return &m_plan; }

    ApproveDesk* approving() { return &m_approving; }

    ConfirmDesk* confirm() { return &m_confirm; }

    SureDesk* sure() { return &m_sure; }

    SessionWindows* sessions() { return &m_sessions; } // terminals and screens, in windows of their own

    ScriptsDesk* scripts() { return &m_scripts; }

    FilesDesk* files() { return &m_files; }

    SettingsDesk* settings() { return &m_settings; }

    RunReview* review() { return &m_review; }

    bool inEditor() const { return m_inEditor; }

    void setInEditor(bool on);
    void setPublishing(Publishing* publishing); // where the catalogue and the policy are, and what Settings changes
    void setRolloutPlans(RolloutPlans* plans);  // they ask in this window from now on

    int place() const { return m_place; }

    void setPlace(int place);
    bool admin() const;

    bool configured() const { return m_core->client()->configured() && !session()->ended(); }

    bool person() const { return session()->person(); }

    QString signInWords() const;

    SetupSteps* steps() { return &m_steps; }

    QString account() const { return session()->label(); }

    QString server() const { return KnownServers::nameOf(m_core->client()->server()); }

    QString connection() const { return status().first; }

    int connectionTone() const { return int(status().second); }

    QString line() const;
    QString updated() const;

    QString message() const { return m_message.text; }

    int messageTone() const { return int(m_message.tone); }

    QString messageAction() const
    {
        return m_message.about == About::Session ? tr("Sign in")
               : m_message.command.isEmpty()     ? QString()
                                                 : tr("Results");
    }

    Q_INVOKABLE void refresh() { m_core->client()->refresh(); }

    Q_INVOKABLE void dismiss() { say({}); }

    Q_INVOKABLE void actOnMessage(); // what messageAction says

    Q_INVOKABLE void askToSignIn() { session()->askToSignIn(); }

    Q_INVOKABLE void signOut() { session()->signOut(); }

    Q_INVOKABLE void send() { m_core->openPush(fleet::CommandAction::Install, {}); } // for nobody yet

    Q_INVOKABLE void openIde() { emit ideWanted(); }

    Q_INVOKABLE void showAccount() { session()->showAccount(); }

    Q_INVOKABLE void openMachine(const QString& id);
    Q_INVOKABLE void openRule(const QString& id);
    Q_INVOKABLE void showCommands();
    Q_INVOKABLE void openMachineSettings(); // of the machine that is chosen
    Q_INVOKABLE void addMachine();          // asks for a new code on the Joining page
    Q_INVOKABLE QString helpPage() const;   // as help::HelpPages has it
    void openSettings(const QString& section);
    Q_INVOKABLE void openKey(const QString& key);  // as KeysDesk has it: "main", "mine", "programs"
    Q_INVOKABLE void takeStep(const QString& key); // or the one that has to come first
    Q_INVOKABLE void hideSteps(bool on);           // for this server
    Q_INVOKABLE void newRollout();
    Q_INVOKABLE QVariantList
    sharedResults(); // {command, title}: pushes that were for every machine chosen, newest first
    Q_INVOKABLE void showShared(const QString& command);  // its results on the machines chosen
    Q_INVOKABLE void showPastScripts();                   // of the machine that is chosen
    Q_INVOKABLE void showMachines(const QString& status); // "" = all

    void handleAction(const QString& action); // "page:machines", "attention", "results:<command>"
    void saveView(QSettings& to) const;
    void restoreView(const QSettings& from);

signals:
    void changed();
    void ideWanted();
    void windowWanted(); // it goes on in the console's own window
    void placeChanged();
    void messageChanged();
    void inEditorChanged();

private:
    void connectCertificates();
    void connectPackager();
    void connectQuestions();
    void askWhenSure();
    void connectHelp();
    void connectMachines();
    void connectSoftware();
    void connectKeys();
    void connectSession();
    void connectClient();
    void connectNotices();
    void connectOutput();
    void lookAtSteps();
    void askForSteps(); // what no other page has asked the server for yet
    SetupSteps::Facts setupFacts();
    SetupSteps::State serverState();
    void showEnding();
    enum class About
    {
        Nothing,
        Work,
        Connection,
        Session
    };

    struct Message
    {
        QString text;
        ui_style::Tone tone = ui_style::Tone::Neutral;
        About about = About::Nothing;
        QString command = {};
    }; // command: whose results are to come

    SessionController* session() const { return m_core->session(); }

    std::pair<QString, ui_style::Tone> status() const;
    void say(const Message& m);
    void offerResults(const QString& command);
    void tellShown();
    void onConnection(bool ok, const QString& problem);
    void onSession();
    void onForgotten(); // signed out: nothing of the fleet stays
    ConsoleCore* m_core;
    SignInModel m_signIn;
    ServersDesk m_servers;
    OverviewModel m_overview;
    SavedRoot m_savedRoot;
    SetupSteps m_steps;
    QStringList m_stepsHidden; // the servers whose steps nobody wants to see
    AlertsDesk m_alerts;
    HelpBoard m_help;
    MachinesDesk m_machines;
    JoiningDesk m_joining;
    MachineSettingsDesk m_machineSettings;
    SendDesk m_sending;
    RolloutsDesk m_rollouts;
    ActivityDesk m_activity;
    SoftwareDesk m_software;
    ComplianceDesk m_compliance;
    packager_ui::PackagerDesk m_packager;
    ScriptsDesk m_scripts;
    FilesDesk m_files;
    AccountsDesk m_accounts;
    MyAccountDesk m_me;
    AccessKeysDesk m_accessKeys;
    KeysDesk m_keys;
    NewFleetDesk m_newFleet;
    CertificateKeeper m_certificates;
    QPointer<Publishing> m_publishing;
    SettingsDesk m_settings;
    PlanForm m_plan;
    ApproveDesk m_approving;
    SureDesk m_sure;
    ConfirmDesk m_confirm;
    RunReview m_review;
    bool m_inEditor = false;
    SessionWindows m_sessions;
    QTimer m_clock;
    int m_place = Overview;
    int m_machinesView = AllMachines;
    bool m_adding = false;
    bool m_wasEnded = false;
    Message m_message;
    QTimer m_goodNews{ this }; // takes a success away again; what went wrong stays until it is closed
};

} // namespace updraft::fleet_ui
