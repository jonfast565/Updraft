#include "updraft/ui/TrayController.h"
#include "updraft/ui/MainWindow.h"
#include "updraft/ui_style/Icons.h"

#include <QAction>
#include <QPainter>
#include <QPixmap>

#include <algorithm>

namespace updraft::ui {

using client::TrayState;

QIcon iconFor(TrayState s, bool monochrome, double progress)
{
    QPixmap pm(64, 64);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing);
    QColor base = monochrome ? QColor(Qt::black) : QColor("#3b82f6");
    p.setBrush(base);
    p.setPen(Qt::NoPen);
    p.drawEllipse(6, 6, 52, 52);
    // A template image (macOS) only has shape, not colour: the glyph must be cut out of the disc to show at all.
    if (monochrome) p.setCompositionMode(QPainter::CompositionMode_Clear);
    p.setPen(QPen(Qt::white, 6, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    p.setBrush(Qt::NoBrush);
    if (s == TrayState::Working && progress >= 0) {
        // progress ring: a thin full track, and a thick arc clockwise from 12 o'clock for how far the job is
        QColor track(Qt::white);
        track.setAlpha(monochrome ? 255 : 90);
        p.setPen(QPen(track, 2));
        p.drawEllipse(17, 17, 30, 30);
        p.setPen(QPen(Qt::white, 7, Qt::SolidLine, Qt::FlatCap));
        const int span = int(-360 * 16 * std::clamp(progress, 0.0, 1.0));
        if (span != 0) p.drawArc(17, 17, 30, 30, 90 * 16, span);
        p.end();
        QIcon icon(pm);
        icon.setIsMask(monochrome);
        return icon;
    }
    switch (s) {   // glyph in the disc: an up arrow (idle), arrows/dots/bang for other states
    case TrayState::Idle: p.drawLine(32, 44, 32, 20); p.drawLine(22, 29, 32, 19); p.drawLine(42, 29, 32, 19); break;
    case TrayState::UpdateAvailable: p.drawLine(32, 20, 32, 44); p.drawLine(22, 35, 32, 45); p.drawLine(42, 35, 32, 45); break;
    case TrayState::Working: case TrayState::Checking: p.drawArc(20, 20, 24, 24, 40 * 16, 270 * 16); break;
    case TrayState::Paused: p.drawLine(25, 22, 25, 42); p.drawLine(39, 22, 39, 42); break;
    case TrayState::Error: p.drawLine(32, 20, 32, 35); p.drawPoint(32, 44); break;
    case TrayState::Offline: p.drawLine(22, 22, 42, 42); p.drawLine(42, 22, 22, 42); break;
    }
    p.end();
    QIcon icon(pm);
    icon.setIsMask(monochrome);   // macOS template image: adapts to light/dark menu bars
    return icon;
}

TrayController::TrayController(client::AgentClient *agent, QObject *parent) : QObject(parent), m_agent(agent)
{
    m_status = m_menu.addAction(tr("Updraft"));
    m_status->setEnabled(false);
    m_time = m_menu.addAction(QString());
    m_time->setEnabled(false);
    m_time->setVisible(false);
    m_tick.setInterval(1000);
    connect(&m_tick, &QTimer::timeout, this, &TrayController::update);
    m_menu.addSeparator();
    using ui_style::Glyph;
    auto *open = m_menu.addAction(ui_style::icon(Glyph::Window), tr("Open Updraft…"));
    auto *check = m_menu.addAction(ui_style::icon(Glyph::Refresh), tr("Check for updates now"));
    m_pause = m_menu.addAction(ui_style::icon(Glyph::Pause), tr("Pause updates"));
    m_pause->setCheckable(true);
    m_menu.addSeparator();
    auto *quit = m_menu.addAction(ui_style::icon(Glyph::Power), tr("Quit"));
    connect(open, &QAction::triggered, this, &TrayController::openWindowRequested);
    connect(check, &QAction::triggered, m_agent, &client::AgentClient::checkNow);
    connect(m_pause, &QAction::triggered, m_agent, &client::AgentClient::setPaused);
    connect(quit, &QAction::triggered, this, &TrayController::quitRequested);
    connect(&m_tray, &QSystemTrayIcon::activated, this, [this](QSystemTrayIcon::ActivationReason r) {
        if (r == QSystemTrayIcon::Trigger || r == QSystemTrayIcon::DoubleClick) emit openWindowRequested();
    });
    m_tray.setContextMenu(&m_menu);

    connect(m_agent, &client::AgentClient::connectionChanged, this, &TrayController::update);
    connect(m_agent, &client::AgentClient::statusChanged, this, &TrayController::update);
    connect(m_agent, &client::AgentClient::productsChanged, this, &TrayController::update);
    connect(m_agent, &client::AgentClient::progressChanged, this, &TrayController::update);
    connect(m_agent, &client::AgentClient::approvalNeeded, this, [this](const QJsonObject &r) {
        if (!r.value("notify").toBool()) return;   // download-only: nobody is told
        m_tray.showMessage(tr("Update ready"), tr("%1 %2 is ready to install. Open Updraft to see what's new.").arg(r.value("product").toString(), r.value("version").toString()),
                           QSystemTrayIcon::Information);
    });
    connect(m_agent, &client::AgentClient::updateReady, this, [this](const QJsonObject &r) {
        const QDateTime at = QDateTime::fromString(r.value("installAt").toString(), Qt::ISODate);
        if (!at.isValid()) return;
        m_tray.showMessage(tr("Update scheduled"), tr("%1 %2 is downloaded and installs %3.").arg(r.value("product").toString(), r.value("version").toString(), MainWindow::friendlyAt(at)),
                           QSystemTrayIcon::Information);
    });
    connect(m_agent, &client::AgentClient::jobFinished, this, [this](const QJsonObject &r) {
        if (r.value("state").toString() == u"awaiting-approval" || r.value("state").toString() == u"ready") return;   // approvalNeeded / updateReady say it
        const bool ok = r.value("ok").toBool();
        m_tray.showMessage(ok ? tr("Update complete") : tr("Update failed"),
                           ok ? tr("%1 %2 is installed.").arg(r.value("product").toString(), r.value("version").toString())
                              : tr("%1 %2: %3").arg(r.value("product").toString(), r.value("version").toString(), r.value("error").toString()),
                           ok ? QSystemTrayIcon::Information : QSystemTrayIcon::Warning);
    });
    update();
}

void TrayController::update()
{
    const TrayState s = m_agent->trayState();
    const QJsonObject p = m_agent->progressNow();
    const QString tip = client::trayTooltip(s, m_agent->status(), p);
#ifdef Q_OS_MACOS
    constexpr bool mono = true;
#else
    constexpr bool mono = false;
#endif
    const bool working = s == TrayState::Working && !p.isEmpty();
    m_tray.setIcon(iconFor(s, mono, working ? p.value("progress").toDouble() : -1));
    m_tray.setToolTip(tip);
    m_status->setText(tip);
    m_time->setText(client::progressTimeText(p));
    m_time->setVisible(working && !m_time->text().isEmpty());
    if (working && !m_tick.isActive()) m_tick.start();
    else if (!working) m_tick.stop();
    m_pause->setChecked(s == TrayState::Paused);
    m_pause->setEnabled(s != TrayState::Offline);
}

} // namespace updraft::ui
