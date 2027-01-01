// +--------------------------------------------------------------------------------------------------+
// | File:        AgentDesk.h                                                                         |
// | Description: Everything the agent's window shows, without the window: how the agent is, its      |
// |              pages (the same as the tabs of the clients for old systems, legacy::Contents), and  |
// |              one message at a time.                                                              |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/ui/Export.h"
#include "updraft/ui/FilesAtWork.h"
#include "updraft/ui/HealthDesk.h"
#include "updraft/ui/HelpDesk.h"
#include "updraft/ui/RightsDesk.h"
#include "updraft/ui/HistoryModel.h"
#include "updraft/ui/ProgramsDesk.h"
#include "updraft/ui/KeepUpdatedDesk.h"
#include "updraft/ui/ProductPage.h"
#include "updraft/ui/ScriptsAhead.h"
#include "updraft/ui/SettingsDesk.h"
#include "updraft/ui/SoftwareDesk.h"
#include "updraft/ui/UpdatesModel.h"
#include "updraft/ui_style/Notifier.h"

#include <QHash>
#include <QObject>
#include <QVariantList>
#include <QtQml/qqmlregistration.h>

namespace updraft::ui
{

// Everything the agent's window shows, without the window: how the agent is, its pages (the same as the tabs of the
// clients for old systems, legacy::Contents), and one message at a time.
class UPDRAFT_UI_EXPORT AgentDesk : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("made by AgentWindow")
    Q_PROPERTY(updraft::ui::UpdatesModel* updates READ updates CONSTANT FINAL)
    Q_PROPERTY(updraft::ui::ProductPage* page READ page CONSTANT FINAL)
    Q_PROPERTY(updraft::ui::HistoryModel* history READ history CONSTANT FINAL)
    Q_PROPERTY(updraft::ui::SoftwareDesk* software READ software CONSTANT FINAL)
    Q_PROPERTY(updraft::ui::HealthDesk* health READ health CONSTANT FINAL)
    Q_PROPERTY(updraft::ui::ProgramsDesk* programs READ programs CONSTANT FINAL)
    Q_PROPERTY(updraft::ui::FilesAtWork* files READ files CONSTANT FINAL)
    Q_PROPERTY(QString filesOff READ filesOff NOTIFY changed FINAL) // why it isn't known what is done
    Q_PROPERTY(updraft::ui::HelpDesk* help READ help CONSTANT FINAL)
    Q_PROPERTY(updraft::ui::RightsDesk* rights READ rights CONSTANT FINAL)
    Q_PROPERTY(updraft::ui::SettingsDesk* settings READ settings CONSTANT FINAL)
    Q_PROPERTY(updraft::ui::KeepUpdatedDesk* keepUpdated READ keepUpdated CONSTANT FINAL)
    Q_PROPERTY(updraft::ui::ScriptsAhead* scripts READ scripts CONSTANT FINAL)
    Q_PROPERTY(int place READ place WRITE setPlace NOTIFY placeChanged FINAL)
    Q_PROPERTY(bool online READ online NOTIFY changed FINAL)
    Q_PROPERTY(bool managed READ managed NOTIFY changed
                   FINAL) // only an administrator may see the updates; software can be got
    Q_PROPERTY(bool canCheck READ canCheck NOTIFY changed FINAL)
    Q_PROPERTY(QString offTitle READ offTitle NOTIFY changed FINAL) // where its pages would be: why there is nothing
    Q_PROPERTY(QString offText READ offText NOTIFY changed FINAL)
    Q_PROPERTY(QString off READ off NOTIFY changed FINAL)                 // the same in few words, beside a control
    Q_PROPERTY(QString softwareOff READ softwareOff NOTIFY changed FINAL) // why there is no software to choose
    Q_PROPERTY(
        QString programsOff READ programsOff NOTIFY changed FINAL) // why there are no programs, "" when there are
    Q_PROPERTY(bool loading READ loading NOTIFY changed FINAL)     // connected, and nothing heard yet
    Q_PROPERTY(bool checking READ checking NOTIFY changed FINAL)
    Q_PROPERTY(bool paused READ paused NOTIFY changed FINAL)
    Q_PROPERTY(QString state READ state NOTIFY changed FINAL)
    Q_PROPERTY(int tone READ tone NOTIFY changed FINAL)
    Q_PROPERTY(QString lastCheck READ lastCheck NOTIFY changed FINAL)
    Q_PROPERTY(QVariantList facts READ facts NOTIFY changed FINAL) // [{label, value}] about this computer
    Q_PROPERTY(QString message READ message NOTIFY messageChanged FINAL)
    Q_PROPERTY(int messageTone READ messageTone NOTIFY messageChanged FINAL)
    Q_PROPERTY(
        QVariantList notifications READ notifications NOTIFY notificationsChanged FINAL) // [{id, title, hint, on}]
    Q_PROPERTY(bool muted READ muted WRITE setMuted NOTIFY notificationsChanged FINAL)
public:
    enum Place
    {
        Updates,
        History,
        Computer,
        Software,
        Programs,
        Files,
        Settings
    };
    Q_ENUM(Place)
    AgentDesk(QtAgentClient* agent, notify::Notifier* notifier, QObject* parent = nullptr);

    UpdatesModel* updates() { return &m_updates; }

    ProductPage* page() { return &m_page; }

    HistoryModel* history() { return &m_history; }

    SoftwareDesk* software() { return &m_software; }

    HealthDesk* health() { return &m_health; }

    HelpDesk* help() { return &m_help; }

    RightsDesk* rights() { return &m_rights; }

    ProgramsDesk* programs() { return &m_programs; }

    FilesAtWork* files() { return &m_files; }

    SettingsDesk* settings() { return &m_settings; }

    KeepUpdatedDesk* keepUpdated() { return &m_keepUpdated; }

    ScriptsAhead* scripts() { return &m_scripts; }

    int place() const { return m_place; }

    Q_INVOKABLE QString helpPage() const; // as help::HelpPages has it

    void setPlace(int place);

    bool online() const { return m_agent->connected(); }

    bool managed() const { return !online() && m_software.online(); }

    bool canCheck() const { return (managed() || online()) && !checking(); }

    QString offTitle() const;
    QString offText() const;
    QString off() const;
    QString softwareOff() const;
    QString programsOff() const;

    QString filesOff() const { return online() ? QString() : off(); }

    bool loading() const { return online() && m_agent->status().isEmpty(); }

    bool checking() const { return m_agent->status().value(u"checking").toBool() || m_software.checking(); }

    bool paused() const { return m_agent->status().value(u"paused").toBool(); }

    QString state() const { return summary().first; }

    int tone() const { return int(summary().second); }

    QString lastCheck() const;
    QVariantList facts() const;

    QString message() const { return m_message.text; }

    int messageTone() const { return int(m_message.tone); }

    QVariantList notifications() const;

    bool muted() const { return m_notifier->muted(); }

    void setMuted(bool on) { m_notifier->setMuted(on); }

    Q_INVOKABLE void setNotification(const QString& id, bool on) { m_notifier->setEnabled(id, on); }

    Q_INVOKABLE void check();

    Q_INVOKABLE void togglePause()
    {
        if (online())
        {
            m_agent->setPaused(!paused());
        }
    }

    Q_INVOKABLE void dismiss() { say({}); }

    // "The channel was not changed: …", for a request the agent refused.
    static QString failureText(const QString& method, const QString& error);

signals:
    void changed();
    void placeChanged();
    void messageChanged();
    void notificationsChanged();

private:
    struct Message
    {
        QString key;
        QString text;
        ui_style::Tone tone = ui_style::Tone::Neutral;
    };

    std::pair<QString, ui_style::Tone> summary() const;
    void say(const Message& m);
    void tell(const Message& m); // a standing fact: once, and again only when it changes
    void clear(const QString& key);
    void refresh();
    void answered(const QString& op, const QString& error, bool pending);
    QtAgentClient* m_agent;
    notify::Notifier* m_notifier;
    UpdatesModel m_updates;
    ProductPage m_page;
    HistoryModel m_history;
    SoftwareDesk m_software;
    HealthDesk m_health;
    ProgramsDesk m_programs;
    FilesAtWork m_files;
    HelpDesk m_help;
    RightsDesk m_rights;
    ScriptsAhead m_scripts;
    SettingsDesk m_settings;
    KeepUpdatedDesk m_keepUpdated;
    int m_place = Updates;
    Message m_message;
    QHash<QString, QString> m_told; // by key: a dismissed message stays dismissed
};

} // namespace updraft::ui
