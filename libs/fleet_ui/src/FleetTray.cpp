#include "updraft/fleet_ui/FleetTray.h"

#include "updraft/console_core/ConsoleCore.h"
#include "updraft/fleet_forms/SessionController.h"
#include "updraft/keys/State.h"
#include "updraft/ui_style/Icons.h"
#include "updraft/ui_style/TrayMenu.h"

#include <QApplication>
#include <QPainter>
#include <QPixmap>

namespace updraft::fleet_ui
{

FleetTray::FleetTray(QObject* parent)
    : QObject(parent)
{
    using ui_style::Glyph;

    m_status = m_menu.addAction(QString());
    m_status->setEnabled(false);
    m_menu.addSeparator();
    connect(m_menu.addAction(ui_style::icon(Glyph::Window), tr("Open Updraft Fleet")), &QAction::triggered, this,
            &FleetTray::openRequested);
    m_signIn = m_menu.addAction(ui_style::icon(Glyph::Person), tr("Sign in…"));
    m_attention = m_menu.addAction(ui_style::icon(Glyph::Alert), tr("Nothing needs attention"));
    m_menu.addSeparator();

    static constexpr struct
    {
        Glyph glyph;
        const char* text;
        const char* page;
    } places[] =
    {
        { Glyph::Computer, QT_TR_NOOP("Machines"), "page:machines" },
        { Glyph::Rollout, QT_TR_NOOP("Rollouts"), "page:rollouts" },
        { Glyph::Details, QT_TR_NOOP("Scripts"), "page:scripts" },
        { Glyph::Shield, QT_TR_NOOP("Compliance"), "page:compliance" }
    };

    for (const auto& p : places)
    {
        const auto openPage = [this, page = QString::fromLatin1(p.page)]
        {
            emit pageRequested(page);
        };

        connect(m_menu.addAction(ui_style::icon(p.glyph), tr(p.text)), &QAction::triggered, this, openPage);
    }

    m_menu.addSeparator();
    m_send = m_menu.addAction(ui_style::icon(Glyph::Update), tr("Send…"));
    m_refresh = m_menu.addAction(ui_style::icon(Glyph::Refresh), tr("Refresh"));
    m_mute = m_menu.addAction(tr("Mute notifications"));
    m_mute->setCheckable(true);
    m_menu.addSeparator();
    connect(m_menu.addAction(ui_style::icon(Glyph::Power), tr("Quit Updraft Fleet")), &QAction::triggered, this,
            &FleetTray::quitRequested);
    connect(m_signIn, &QAction::triggered, this, &FleetTray::signInRequested);
    connect(m_attention, &QAction::triggered, this, &FleetTray::attentionRequested);
    connect(m_send, &QAction::triggered, this, &FleetTray::sendRequested);
    connect(m_refresh, &QAction::triggered, this, &FleetTray::refreshRequested);
    connect(m_mute, &QAction::toggled, this, &FleetTray::muteToggled);

    const auto openWindow = [this]
    {
        emit openRequested();
    };

    ui_style::TrayMenu::attach(&m_tray, &m_menu, openWindow);
    setStatus(false, false, 0);
}

FleetTray::State FleetTray::stateFor(bool configured, bool connected, int attention)
{
    if (!configured)
    {
        return State::NotConnected;
    }

    if (!connected)
    {
        return State::Disconnected;
    }

    return attention > 0 ? State::Attention : State::Healthy;
}

QString FleetTray::tooltipFor(State s, int attention)
{
    switch (s)
    {
    case State::NotConnected:
        return tr("Updraft Fleet: not connected");
    case State::Disconnected:
        return tr("Updraft Fleet: can't reach the server");
    case State::Attention:
        return tr("Updraft Fleet: %n machine(s) need attention", nullptr, attention);
    case State::Healthy:
        break;
    }

    return tr("Updraft Fleet: all machines healthy");
}

// A tile over three machines, so that its outline is not the agent's square, whatever the state. In the tile the up
// arrow; a bang for attention, a cross when the server can't be reached, a dash when not set up.
// `monochrome` cuts the glyph out of it so macOS can draw it as a template image.
QIcon FleetTray::iconFor(State s, bool monochrome)
{
    QPixmap pm(64, 64);

    pm.fill(Qt::transparent);

    QPainter painter(&pm);

    painter.setRenderHint(QPainter::Antialiasing);

    const QColor base = monochrome              ? QColor(Qt::black)
                        : s == State::Attention ? QColor("#d97706")
                        : s == State::Healthy   ? QColor("#0f9d8a")
                                                : QColor("#64748b");

    painter.setBrush(base);
    painter.setPen(Qt::NoPen);
    painter.drawRect(6, 3, 52, 40);

    for (const int x : { 6, 26, 46 })
    {
        painter.drawRect(x, 49, 12, 12);
    }

    painter.translate(0, -9); // the glyphs are drawn round the middle of the icon, the tile is higher

    if (monochrome)
    {
        painter.setCompositionMode(QPainter::CompositionMode_Clear);
    }

    painter.setPen(QPen(Qt::white, 6, Qt::SolidLine, Qt::SquareCap, Qt::MiterJoin));
    painter.setBrush(Qt::NoBrush);

    switch (s)
    {
    case State::Healthy:
        painter.drawLine(32, 44, 32, 20);
        painter.drawLine(22, 29, 32, 19);
        painter.drawLine(42, 29, 32, 19);
        break;
    case State::Attention:
        painter.drawLine(32, 19, 32, 35);
        painter.drawPoint(32, 45);
        break;
    case State::Disconnected:
        painter.drawLine(22, 22, 42, 42);
        painter.drawLine(42, 22, 22, 42);
        break;
    case State::NotConnected:
        painter.drawLine(22, 32, 42, 32);
        break;
    }

    painter.end();

    QIcon icon(pm);

    icon.setIsMask(monochrome);
    return icon;
}

void FleetTray::serve(ConsoleCore* core, std::function<void(const QString&)> go)
{
    connect(core, &ConsoleCore::statusChanged, this, &FleetTray::setStatus);

    auto onOpenRequested = [go]
    {
        go(QStringLiteral("open"));
    };

    connect(this, &FleetTray::openRequested, core, std::move(onOpenRequested));

    auto onAttentionRequested = [go]
    {
        go(QStringLiteral("attention"));
    };

    connect(this, &FleetTray::attentionRequested, core, std::move(onAttentionRequested));
    connect(this, &FleetTray::pageRequested, core, go);
    connect(this, &FleetTray::refreshRequested, core->client(), &QtFleetClient::refresh);

    auto onSignInRequested = [core, go]
    {
        go(QStringLiteral("open"));

        if (!QApplication::activeModalWidget())
        {
            core->session()->askToSignIn(); // the menu works while a dialog is open
        }
    };

    connect(this, &FleetTray::signInRequested, core, std::move(onSignInRequested));

    auto onSendRequested = [core, go]
    {
        go(QStringLiteral("open"));

        if (!QApplication::activeModalWidget())
        {
            core->openPush(fleet::CommandAction::Install, {});
        }
    };

    connect(this, &FleetTray::sendRequested, core, std::move(onSendRequested));
}

void FleetTray::setStatus(bool configured, bool connected, int attention)
{
    m_state = stateFor(configured, connected, attention);

#ifdef Q_OS_MACOS
    constexpr bool mono = true;
#else
    constexpr bool mono = false;
#endif

    m_tray.setIcon(iconFor(m_state, mono));
    m_tray.setToolTip(tooltipFor(m_state, attention));
    m_attention->setText(attention > 0 ? tr("%n machine(s) need attention", nullptr, attention)
                                       : tr("Nothing needs attention"));
    m_attention->setEnabled(m_state == State::Attention);
    m_attention->setVisible(connected);
    m_status->setText(tooltipFor(m_state, attention));
    m_signIn->setVisible(!configured);
    m_send->setEnabled(connected);
    m_refresh->setEnabled(configured);
}

} // namespace updraft::fleet_ui
