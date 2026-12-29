#include "updraft/fleet_ui/SettingsDesk.h"

#include "updraft/fleet_ui/DesktopDesk.h"
#include "updraft/quick_style/Look.h"

namespace updraft::fleet_ui
{

using quick_style::Look;
using quick_style::Theme;
using ui_style::Tone;

SettingsDesk::SettingsDesk(ConsoleCore* core, QObject* parent)
    : QObject(parent),
      m_core(core),
      m_trust(core->fleetTrust(), core->client()),
      m_github(core),
      m_alerts(core),
      m_sections({ "text", "line", "tone" })
{
    using C = QtFleetClient;

    connect(&m_trust, &FleetDesk::changed, this, &SettingsDesk::look);
    connect(&m_keys, &SavedKeysDesk::changed, this, &SettingsDesk::look);
    connect(&m_publishing, &PublishingForm::changed, this, &SettingsDesk::look);
    connect(&m_notices, &NoticesDesk::changed, this, &SettingsDesk::look);
    connect(&m_alerts, &AlertsForm::changed, this, &SettingsDesk::look);
    connect(core->session(), &SessionController::forgotten, &m_alerts, &AlertsForm::empty);
    connect(core->session(), &SessionController::forgotten, &m_github, &GitHubTokenForm::empty);

    const auto onConnectionChanged = [this](bool on)
    {
        if (on && m_shown)
        {
            m_github.load();
            m_alerts.load();
        }
    };

    connect(core->client(), &C::connectionChanged, this, onConnectionChanged);
    connect(Theme::instance(), &Theme::changed, this, &SettingsDesk::look);
    connect(core->client(), &C::connectionChanged, this, &SettingsDesk::look);
    connect(core, &ConsoleCore::connecting, this, &SettingsDesk::look);
    connect(core->session(), &SessionController::changed, this, &SettingsDesk::look);
    connect(core->session(), &SessionController::forgotten, &m_publishing, &PublishingForm::forget);
    connect(core->fleetTrust(), &FleetTrust::changed, &m_keys, &SavedKeysDesk::refresh); // whose they are
    connect(core->fleetTrust(), &FleetTrust::keySwitched, &m_keys, &SavedKeysDesk::refresh);
    connect(&m_keys, &SavedKeysDesk::saved, core->privateScripts(), &PrivateScripts::savedKeysChanged);
    look();
}

void SettingsDesk::setAsk(const SureQuestion::Ask& ask)
{
    m_trust.setAsk(ask);
    m_keys.setAsk(ask);
    m_github.setAsk(ask);
}

void SettingsDesk::setShown(bool on)
{
    m_shown = on;

    if (on)
    {
        m_keys.refresh();
        m_github.load();
        m_alerts.load();
    }
    else
    {
        m_publishing.forget();
        m_alerts.forget();
    }
}

QString SettingsDesk::address() const
{
    const QUrl url = m_core->client()->server();

    return url.isEmpty() ? tr("None yet") : url.toString(QUrl::RemoveUserInfo);
}

QVariantList SettingsDesk::colors()
{
    const QStringList names
    {
        tr("Light mode, main color"), tr("Light mode, gray"), tr("Dark mode, main color"), tr("Dark mode, gray")
    };

    const QStringList usual = Look::standards();
    QVariantList out;

    for (int i = 0; i < Theme::Slots; ++i)
    {
        const QColor own = Theme::instance()->chosen(i);
        out << QVariantMap
        {
            {
                "name",
                names[i]
            },
            {
                "value",
                own.isValid() ? own.name() : tr("%1, standard").arg(usual[i])
            },
            {
                "color",
                own.isValid() ? own.name() : usual[i]
            }
        };
    }

    return out;
}

void SettingsDesk::setSettings(QSettings* settings)
{
    m_settings = settings;
    look();
}

bool SettingsDesk::lighterSessions() const
{
    return m_settings->value(DesktopDesk::kLighter, false).toBool();
}

void SettingsDesk::setLighterSessions(bool on)
{
    m_settings->setValue(DesktopDesk::kLighter, on);
    look();
}

void SettingsDesk::look()
{
    QList<QVariantMap> rows;

    const auto row = [&](const char* key, const QString& text, const QString& line, Tone tone = Tone::Neutral)
    {
        rows << section(key, text, line, tone);
    };

    const auto* client = m_core->client();

    m_publishing.setServer(client->server().toString(QUrl::RemoveUserInfo));

    bool own = false;

    for (int i = 0; i < Theme::Slots; ++i)
    {
        own = own || Theme::instance()->chosen(i).isValid();
    }

    row("server", tr("Server"),
        client->connected()   ? client->server().host()
        : problem().isEmpty() ? tr("Not connected")
                              : tr("Can't be reached"),
        client->connected() || problem().isEmpty() ? Tone::Neutral : Tone::Danger);
    row("fleet", tr("Fleet"),
        !m_trust.trouble().isEmpty() ? tr("Something is wrong")
        : m_trust.known()            ? m_trust.fleet()
                                     : tr("No root certificate"),
        !m_trust.trouble().isEmpty() ? Tone::Danger
        : m_trust.known()            ? Tone::Neutral
                                     : Tone::Warning);
    row("keys", tr("Your approval keys"), m_keys.inUse(), m_keys.trouble().isEmpty() ? Tone::Neutral : Tone::Danger);
    row("publishing", tr("Publishing"), m_publishing.edited() ? tr("Not saved yet") : m_publishing.now(),
        m_publishing.edited() ? Tone::Warning : Tone::Neutral);
    row("alerts", tr("Alerts"),
        m_alerts.edited()                                                           ? tr("Not saved yet")
        : !m_alerts.mailTrouble().isEmpty() || !m_alerts.webhookTrouble().isEmpty() ? tr("Can't be sent")
                                                                                    : m_alerts.summary(),
        m_alerts.edited()                                                           ? Tone::Warning
        : !m_alerts.mailTrouble().isEmpty() || !m_alerts.webhookTrouble().isEmpty() ? Tone::Danger
                                                                                    : Tone::Neutral);
    row("screens", tr("Screen sharing"), lighterSessions() ? tr("Lighter sessions") : tr("Standard"));
    row("notifications", tr("Notifications"), m_notices.muted() ? tr("Muted") : tr("On"));
    row("colors", tr("Colors"), own ? tr("Your own") : tr("Standard"));
    m_sections.put(rows);
    emit changed();
}

QVariantMap SettingsDesk::section(const char* key, const QString& text, const QString& line, Tone tone)
{
    return { { "key", key }, { "text", text }, { "line", line }, { "tone", int(tone) } };
}

QString SettingsDesk::title() const
{
    const int row = m_sections.rowOf(m_chosen);

    return row < 0 ? QString() : m_sections.rows()[row].value(QStringLiteral("text")).toString();
}

void SettingsDesk::choose(const QString& section)
{
    if (section == m_chosen || m_sections.rowOf(section) < 0)
    {
        return;
    }

    m_publishing.forget();
    m_alerts.forget();
    m_chosen = section;
    emit chosenChanged();

    if (section == u"keys")
    {
        m_keys.refresh();
    }

    if (section == u"server")
    {
        m_github.load();
    }

    if (section == u"alerts")
    {
        m_alerts.load();
    }
}

} // namespace updraft::fleet_ui
