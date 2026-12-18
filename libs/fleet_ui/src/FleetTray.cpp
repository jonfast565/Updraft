#include "updraft/fleet_ui/FleetTray.h"
#include "updraft/ui_style/Icons.h"

#include <QPainter>
#include <QPixmap>

namespace updraft::fleet_ui {

FleetTray::FleetTray(QObject *parent) : QObject(parent)
{
    using ui_style::Glyph;
    auto *open = m_menu.addAction(ui_style::icon(Glyph::Window), tr("Open Updraft Fleet…"));
    auto *refresh = m_menu.addAction(ui_style::icon(Glyph::Refresh), tr("Refresh now"));
    m_menu.addSeparator();
    m_attention = m_menu.addAction(ui_style::icon(Glyph::Alert), tr("Nothing needs attention"));
    m_attention->setEnabled(false);
    m_mute = m_menu.addAction(tr("Mute notifications"));
    m_mute->setCheckable(true);
    m_menu.addSeparator();
    auto *quit = m_menu.addAction(ui_style::icon(Glyph::Power), tr("Quit"));
    connect(open, &QAction::triggered, this, &FleetTray::openRequested);
    connect(refresh, &QAction::triggered, this, &FleetTray::refreshRequested);
    connect(m_attention, &QAction::triggered, this, &FleetTray::attentionRequested);
    connect(m_mute, &QAction::toggled, this, &FleetTray::muteToggled);
    connect(quit, &QAction::triggered, this, &FleetTray::quitRequested);
    connect(&m_tray, &QSystemTrayIcon::activated, this, [this](QSystemTrayIcon::ActivationReason r) {
        if (r == QSystemTrayIcon::Trigger || r == QSystemTrayIcon::DoubleClick) emit openRequested();
    });
    m_tray.setContextMenu(&m_menu);
    setStatus(false, false, 0);
}

FleetTray::State FleetTray::stateFor(bool configured, bool connected, int attention)
{
    if (!configured) return State::NotConnected;
    if (!connected) return State::Disconnected;
    return attention > 0 ? State::Attention : State::Healthy;
}

QString FleetTray::tooltipFor(State s, int attention)
{
    switch (s) {
    case State::NotConnected: return tr("Updraft Fleet: not connected");
    case State::Disconnected: return tr("Updraft Fleet: can't reach the server");
    case State::Attention: return tr("Updraft Fleet: %n machine(s) need attention", nullptr, attention);
    case State::Healthy: break;
    }
    return tr("Updraft Fleet: all machines healthy");
}

// A disc with the up arrow; a bang for attention, a cross when the server can't be reached, a dash when not set up.
// `monochrome` cuts the glyph out of the disc so macOS can draw it as a template image.
QIcon FleetTray::iconFor(State s, bool monochrome)
{
    QPixmap pm(64, 64);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing);
    const QColor base = monochrome ? QColor(Qt::black) : s == State::Attention ? QColor("#d97706") : s == State::Healthy ? QColor("#0f9d8a")
                                                        : QColor("#64748b");
    p.setBrush(base);
    p.setPen(Qt::NoPen);
    p.drawEllipse(6, 6, 52, 52);
    if (monochrome) p.setCompositionMode(QPainter::CompositionMode_Clear);
    p.setPen(QPen(Qt::white, 6, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    p.setBrush(Qt::NoBrush);
    switch (s) {
    case State::Healthy: p.drawLine(32, 44, 32, 20); p.drawLine(22, 29, 32, 19); p.drawLine(42, 29, 32, 19); break;
    case State::Attention: p.drawLine(32, 19, 32, 35); p.drawPoint(32, 45); break;
    case State::Disconnected: p.drawLine(22, 22, 42, 42); p.drawLine(42, 22, 22, 42); break;
    case State::NotConnected: p.drawLine(22, 32, 42, 32); break;
    }
    p.end();
    QIcon icon(pm);
    icon.setIsMask(monochrome);
    return icon;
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
    m_attention->setText(attention > 0 ? tr("%n machine(s) need attention", nullptr, attention) : tr("Nothing needs attention"));
    m_attention->setEnabled(attention > 0);
}

} // namespace updraft::fleet_ui
