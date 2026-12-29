// +--------------------------------------------------------------------------------------------------+
// | File:        SettingsDesk.h                                                                      |
// | Description: The Settings page: its sections, and which one is open.                             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-29                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/fleet_ui/AlertsForm.h"
#include "updraft/fleet_ui/ConsoleCore.h"
#include "updraft/fleet_ui/FleetDesk.h"
#include "updraft/fleet_ui/GitHubTokenForm.h"
#include "updraft/fleet_ui/NoticesDesk.h"
#include "updraft/fleet_ui/PublishingForm.h"
#include "updraft/fleet_ui/SavedKeysDesk.h"

#include <QSettings>

namespace updraft::fleet_ui
{

// The Settings page: its sections, and which one is open. It works signed out: all but the server is about this
// computer.
class UPDRAFT_FLEET_UI_EXPORT SettingsDesk : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("made by ConsoleDesk")
    Q_PROPERTY(updraft::quick_style::RowsModel* sections READ sections CONSTANT FINAL)
    Q_PROPERTY(QString chosen READ chosen WRITE choose NOTIFY chosenChanged FINAL)
    Q_PROPERTY(QString title READ title NOTIFY chosenChanged FINAL)
    Q_PROPERTY(QString address READ address NOTIFY changed FINAL) // of the server, "None yet"
    Q_PROPERTY(QString problem READ problem NOTIFY changed FINAL) // why it can't be reached
    Q_PROPERTY(updraft::fleet_ui::FleetDesk* trust READ trust CONSTANT FINAL)
    Q_PROPERTY(updraft::fleet_ui::SavedKeysDesk* keys READ keys CONSTANT FINAL)
    Q_PROPERTY(updraft::fleet_ui::PublishingForm* publishing READ publishing CONSTANT FINAL)
    Q_PROPERTY(updraft::fleet_ui::GitHubTokenForm* github READ github CONSTANT FINAL)
    Q_PROPERTY(updraft::fleet_ui::AlertsForm* alerts READ alerts CONSTANT FINAL)
    Q_PROPERTY(updraft::fleet_ui::NoticesDesk* notices READ notices CONSTANT FINAL)
    Q_PROPERTY(bool lighterSessions READ lighterSessions WRITE setLighterSessions NOTIFY changed
                   FINAL)                                            // of screens; counts from the next one
    Q_PROPERTY(QVariantList colors READ colors NOTIFY changed FINAL) // {name, value, color}: what is in use
public:
    explicit SettingsDesk(ConsoleCore* core, QObject* parent = nullptr);
    void setAsk(const SureQuestion::Ask& ask);

    void setPublishing(Publishing* publishing) { m_publishing.setPublishing(publishing); }

    void setNotifier(notify::Notifier* notifier) { m_notices.setNotifier(notifier); }

    void setSettings(QSettings* settings); // instead of the application's
    void setShown(bool on);                // the page is on screen

    RowsModel* sections() { return &m_sections; }

    QString chosen() const { return m_chosen; }

    void choose(const QString& section);
    QString title() const;
    QString address() const;

    QString problem() const { return m_core->client()->problem(); }

    FleetDesk* trust() { return &m_trust; }

    SavedKeysDesk* keys() { return &m_keys; }

    PublishingForm* publishing() { return &m_publishing; }

    GitHubTokenForm* github() { return &m_github; }

    AlertsForm* alerts() { return &m_alerts; }

    NoticesDesk* notices() { return &m_notices; }

    bool lighterSessions() const;
    void setLighterSessions(bool on);
    static QVariantList colors();

signals:
    void changed();
    void chosenChanged();

private:
    void look();
    static QVariantMap section(const char* key, const QString& text, const QString& line, ui_style::Tone tone);
    ConsoleCore* m_core;
    FleetDesk m_trust;
    SavedKeysDesk m_keys;
    PublishingForm m_publishing;
    GitHubTokenForm m_github;
    AlertsForm m_alerts;
    NoticesDesk m_notices;
    RowsModel m_sections;
    QSettings m_ownSettings;
    QSettings* m_settings = &m_ownSettings;
    QString m_chosen = QStringLiteral("server");
    bool m_shown = false;
};

} // namespace updraft::fleet_ui
