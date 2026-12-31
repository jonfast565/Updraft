// +--------------------------------------------------------------------------------------------------+
// | File:        ManageDesk.h                                                                        |
// | Description: The services, the processes and the log of one machine, live, without its window:   |
// |              asked for with an approved manage command, which the machine's owner must allow.    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/console_core/FleetSettings.h"
#include "updraft/session_ui/Export.h"
#include "updraft/session_ui/ManageList.h"
#include "updraft/session_ui/ManageLog.h"
#include "updraft/session_ui/ProcessList.h"
#include "updraft/session_ui/ServiceList.h"
#include "updraft/session_ui/SessionDesk.h"

namespace updraft::fleet_ui
{

// The services, the processes and the log of one machine, live, without its window: asked for with an approved manage
// command, which the machine's owner must allow. What stops something asks first.
class UPDRAFT_SESSION_UI_EXPORT ManageDesk : public SessionDesk
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("made by SessionWindows")
    Q_PROPERTY(bool control READ control WRITE setControl NOTIFY changed FINAL) // what to ask for
    Q_PROPERTY(bool mayControl READ mayControl NOTIFY changed FINAL)            // what the session has
    Q_PROPERTY(Tab tab READ tab WRITE setTab NOTIFY changed FINAL)
    Q_PROPERTY(bool watched READ watched WRITE setWatched NOTIFY changed FINAL) // somebody can see the window
    Q_PROPERTY(updraft::fleet_ui::ManageList* services READ services CONSTANT FINAL)
    Q_PROPERTY(updraft::fleet_ui::ManageList* processes READ processes CONSTANT FINAL)
    Q_PROPERTY(updraft::fleet_ui::ManageLog* log READ log CONSTANT FINAL)
    Q_PROPERTY(QString stats READ stats NOTIFY statsChanged FINAL)
    Q_PROPERTY(QString said READ said NOTIFY changed FINAL) // what is being done, or what came of it
    Q_PROPERTY(int saidTone READ saidTone NOTIFY changed FINAL)
public:
    enum Tab
    {
        Services,
        Processes,
        Log
    };
    Q_ENUM(Tab)
    ManageDesk(ConsoleCore* core, const QString& machine, const QString& machineName, QSettings* settings = nullptr,
               QObject* parent = nullptr);
    ~ManageDesk() override;
    static QString reasonText(const QString& code); // a sentence, "" for ""

    bool control() const { return m_askControl; }

    void setControl(bool on);

    bool mayControl() const { return m_live && m_control; }

    Tab tab() const { return m_tab; }

    void setTab(Tab tab);

    bool watched() const { return m_watched; }

    void setWatched(bool on);

    ManageList* services() { return &m_services; }

    ManageList* processes() { return &m_processes; }

    ManageLog* log() { return &m_log; }

    QString stats() const { return m_stats; }

    QString said() const { return m_said; }

    int saidTone() const { return m_saidTone; }

    bool live() const override { return m_live; }

    bool waiting() const override { return m_acting != 0 || SessionDesk::waiting(); }

    Q_INVOKABLE void act(const QString& op); // with the one that is chosen on this tab
    Q_INVOKABLE void showLogOf();            // of the chosen service
    Q_INVOKABLE void refresh();              // this tab, now

signals:
    void statsChanged();

protected:
    fleet::BuiltCommand command(const fleet::SessionGrant& common, std::int64_t lastSerial) override;
    void connectTo(std::unique_ptr<sealed::Link> link, const fleet::SessionGrant& grant,
                   sealed::Handshake::KeyPair keys, const std::string& knownKey) override;

    bool connected() const override { return m_session != nullptr; }

    void accepted() override;
    void requested() override;

    void hangUp() override { m_session->end(); }

    void drop() override;
    QString reason(const QString& code) const override;
    QString howToCompare(const QString& code, const QString& print) const override;
    QString liveHint(bool capturing) const override;

private:
    // What can be done to a service, with the words for it. A title: it is asked first.
    struct ServiceAct
    {
        manage::ServiceOp op;
        QString doing;
        QString done;
        QString title;
        QString words;
        QString verb;
    };

    manage::ViewerSession::Events events();
    void addListEvents(manage::ViewerSession::Events* events, int turn); // services, processes and the log
    void onWelcome(const manage::Messages::Welcome& w);
    void onDone(std::uint32_t id, const std::string& reason);
    void actOnService(const QString& op);
    static QHash<QString, ServiceAct> serviceActs();
    void actOnProcess(bool force);
    void showPeoples();
    void letPeople(bool on); // restart the chosen service from their own window
    static base::Json withService(const base::Json& now, const std::string& id, bool on); // `now` with or without it
    void doIt(const QString& doing, const QString& done, const std::function<std::uint32_t()>& send);
    void say(const QString& text, int tone);
    void showDoing();
    void showStats();

    ServiceList m_services;
    ProcessList m_processes;
    ManageLog m_log;
    FleetSettings m_settings; // the machine's, by the server's reckoning
    QTimer m_tick;
    Tab m_tab = Services;
    bool m_askControl = false;
    bool m_control = false;
    bool m_live = false;
    bool m_watched = true;
    bool m_asked = false;       // a list is on its way
    int m_sinceList = 0;        // seconds
    std::uint32_t m_acting = 0; // the number of what is being done
    QString m_stats;
    QString m_said;
    QString m_doneText;
    int m_saidTone = 1;
    std::int64_t m_ends = 0;
    std::unique_ptr<manage::ViewerSession> m_session; // last: its thread uses the ones above
};

} // namespace updraft::fleet_ui
