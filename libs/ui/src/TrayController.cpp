#include "updraft/ui/TrayController.h"

#include "updraft/ui/WorkPanel.h"
#include "updraft/ui/MainWindow.h"
#include "updraft/ui_style/Icons.h"

#include "updraft/ui_style/NotificationPrefs.h"

#include <QAction>
#include <QCoreApplication>
#include <QFileInfo>
#include <QJsonArray>
#include <QProcess>
#include <QDialog>
#include <QDialogButtonBox>
#include <QVBoxLayout>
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

TrayController::TrayController(QtAgentClient *agent, QSettings *settings, QObject *parent)
    : QObject(parent), m_agent(agent), m_sink(&m_tray), m_notifier(&m_sink, settings ? settings : &m_ownSettings)
{
    for (const auto &c : notificationCategories()) m_notifier.addCategory(c);
    m_status = m_menu.addAction(tr("Updraft"));
    m_status->setEnabled(false);
    m_time = m_menu.addAction(QString());
    m_time->setEnabled(false);
    m_time->setVisible(false);
    m_tick.setInterval(1000);
    connect(&m_tick, &QTimer::timeout, this, &TrayController::update);
    m_menu.addSeparator();
    using ui_style::Glyph;
    auto *open = m_menu.addAction(ui_style::icon(Glyph::Window), tr("Open Updraft"));
    m_check = m_menu.addAction(ui_style::icon(Glyph::Refresh), tr("Check for updates"));
    m_maintain = m_menu.addMenu(ui_style::icon(Glyph::Settings), tr("Change or repair"));
    m_maintain->menuAction()->setVisible(false);
    m_pause = m_menu.addAction(ui_style::icon(Glyph::Pause), tr("Pause updates"));
    m_pause->setCheckable(true);
    auto *prefs = m_menu.addAction(ui_style::icon(Glyph::Settings), tr("Notifications…"));
    connect(prefs, &QAction::triggered, this, &TrayController::showNotificationSettings);
    m_menu.addSeparator();
    auto *quit = m_menu.addAction(ui_style::icon(Glyph::Power), tr("Quit Updraft"));
    connect(open, &QAction::triggered, this, &TrayController::openWindowRequested);
    connect(m_check, &QAction::triggered, m_agent, &QtAgentClient::checkNow);
    connect(m_pause, &QAction::triggered, m_agent, &QtAgentClient::setPaused);
    connect(quit, &QAction::triggered, this, &TrayController::quitRequested);
    connect(&m_tray, &QSystemTrayIcon::activated, this, [this](QSystemTrayIcon::ActivationReason r) {
        if (r == QSystemTrayIcon::Trigger || r == QSystemTrayIcon::DoubleClick) emit openWindowRequested();
    });
    m_tray.setContextMenu(&m_menu);

    connect(m_agent, &QtAgentClient::connectionChanged, this, &TrayController::update);
    connect(m_agent, &QtAgentClient::statusChanged, this, &TrayController::update);
    connect(m_agent, &QtAgentClient::productsChanged, this, &TrayController::update);
    connect(m_agent, &QtAgentClient::productsChanged, this, &TrayController::updateMaintenance);
    connect(m_agent, &QtAgentClient::progressChanged, this, &TrayController::update);
    connectNotifications();
    connect(&m_notifier, &notify::Notifier::clicked, this, [this](const QString &) { emit openWindowRequested(); });
    update();
}

QString TrayController::setupProgram()
{
#ifdef Q_OS_WIN
    const QString name = QStringLiteral("updraft-setup.exe");
#else
    const QString name = QStringLiteral("updraft-setup");
#endif
    QStringList places{QCoreApplication::applicationDirPath()};
#ifdef Q_OS_MACOS
    places << places.first() + QStringLiteral("/../../../bin");   // Updraft.app beside bin/, as it is installed
#endif
    for (const QString &dir : places)
        if (const QFileInfo f(dir + u'/' + name); f.isFile() && f.isExecutable()) return f.canonicalFilePath();
    return {};
}

// Repair installs the version that is there once more, through the agent. Change opens the product's own setup, which asks
// for administrator rights itself when it needs them.
void TrayController::updateMaintenance()
{
    const QString setup = m_setup.isEmpty() ? setupProgram() : m_setup;
    m_maintain->clear();
    for (const QJsonValue &v : m_agent->products()) {
        const QJsonObject p = v.toObject();
        const QString name = p.value("name").toString(), version = p.value("installed").toString(), dir = p.value("changeDir").toString();
        if (!p.value("repairable").toBool()) continue;
        QMenu *product = m_maintain->addMenu(QStringLiteral("%1 %2").arg(name, version).replace(u'&', QStringLiteral("&&")));
        if (!setup.isEmpty() && !dir.isEmpty())
            connect(product->addAction(tr("Change…")), &QAction::triggered, this, [this, setup, dir, name] { change(setup, dir, name); });
        connect(product->addAction(tr("Repair")), &QAction::triggered, this, [this, name, version] { m_agent->install(name, version); });
    }
    m_maintain->menuAction()->setVisible(!m_maintain->isEmpty());
}

void TrayController::change(const QString &setup, const QString &dir, const QString &product)
{
    if (QProcess::startDetached(setup, {QStringLiteral("--modify"), dir})) return;
    announce("problems", "change:" + product, tr("Could not open the setup"), tr("%1 was not changed.").arg(product), notify::Severity::Warning);
}

void TrayController::update()
{
    const TrayState s = m_agent->trayState();
    const QJsonObject p = m_agent->progressNow();
    const QString tip = QtAgentClient::trayTooltip(s, m_agent->status(), p);
#ifdef Q_OS_MACOS
    constexpr bool mono = true;
#else
    constexpr bool mono = false;
#endif
    const bool working = s == TrayState::Working && !p.isEmpty();
    m_tray.setIcon(iconFor(s, mono, working ? p.value("progress").toDouble() : -1));
    m_tray.setToolTip(tip);
    m_status->setText(tip);
    m_time->setText(QtAgentClient::progressTimeText(p));
    m_time->setVisible(working && !m_time->text().isEmpty());
    if (working && !m_tick.isActive()) m_tick.start();
    else if (!working) m_tick.stop();
    m_pause->setChecked(m_agent->status().value(u"paused").toBool());   // not the icon's state: a failed check outranks it there
    for (QAction *a : {m_pause, m_check}) a->setEnabled(m_agent->connected());
}

} // namespace updraft::ui

namespace updraft::ui {

QList<notify::NotificationCategory> TrayController::notificationCategories()
{
    return {{"updates", tr("Updates"), tr("An update is ready, scheduled or installed."), true},
            {"problems", tr("Failures and rollbacks"), tr("An update failed or was rolled back."), true},
            {"agent", tr("Agent connection"), tr("The update agent stops responding, or comes back."), true},
            {"desktop", tr("Screen sharing and terminals"), tr("Someone asks to see or control this screen, or opens a terminal here; how it went."), true},
            {"restart", tr("Restarts"), tr("This computer is going to restart. The last warning always shows."), true}};
}

void TrayController::announce(const QString &category, const QString &key, const QString &title, const QString &body, notify::Severity sev)
{
    m_notifier.notify({category, key, title, body, sev, QStringLiteral("window")});
}

void TrayController::connectNotifications()
{
    using notify::Severity;
    const auto name = [](const QJsonObject &r) { return QStringLiteral("%1 %2").arg(r.value("product").toString(), r.value("version").toString()); };
    connect(m_agent, &QtAgentClient::terminalNotice, this, [this](const QString &text) {
        // each one is told, also when the last one read the same
        announce("desktop", QStringLiteral("terminal/%1").arg(QDateTime::currentMSecsSinceEpoch()), tr("Terminal"), text, Severity::Warning);
    });
    connect(m_agent, &QtAgentClient::approvalNeeded, this, [this, name](const QJsonObject &r) {
        if (!r.value("notify").toBool()) return;   // download-only: nobody is told
        announce("updates", "ready:" + name(r), tr("Update ready"), tr("%1 is ready to install. Open Updraft to see what's new.").arg(name(r)), Severity::Info);
    });
    connect(m_agent, &QtAgentClient::updateReady, this, [this, name](const QJsonObject &r) {
        if (r.value("reason").toString() == u"in-use") {
            announce("updates", "open:" + name(r), tr("Update ready"), tr("Close %1 to install %2.").arg(ProductView::openApplication(r), name(r)), Severity::Info);
            return;
        }
        const QDateTime at = QDateTime::fromString(r.value("installAt").toString(), Qt::ISODate);
        if (!at.isValid()) return;
        announce("updates", "scheduled:" + name(r), tr("Update scheduled"), tr("%1 is downloaded and installs %2.").arg(name(r), MainWindow::friendlyAt(at)), Severity::Info);
    });
    connect(m_agent, &QtAgentClient::jobFinished, this, [this, name](const QJsonObject &r) {
        const QString state = r.value("state").toString();
        if (state == u"awaiting-approval" || state == u"ready") return;   // approvalNeeded / updateReady say it
        if (r.value("ok").toBool()) { announce("updates", "done:" + name(r), tr("Update complete"), tr("%1 is installed.").arg(name(r)), Severity::Info); return; }
        if (WorkPanel::stopped(r)) return announce("updates", "stopped:" + name(r), tr("Update stopped"), tr("%1 was not installed.").arg(name(r)), Severity::Info);
        const bool back = state == u"rolledback";
        announce("problems", (back ? "rolledback:" : "failed:") + name(r), back ? tr("Update rolled back") : tr("Update failed"),
                 back ? tr("%1 did not work and was undone. %2").arg(name(r), r.value("error").toString()) : tr("%1: %2").arg(name(r), r.value("error").toString()),
                 back ? Severity::Warning : Severity::Critical);
    });
    connect(m_agent, &QtAgentClient::connectionChanged, this, [this](bool ok) {
        const int was = m_wasConnected;
        m_wasConnected = ok ? 1 : 0;
        if (was == 1 && !ok) announce("agent", "lost", tr("Lost the update agent"), tr("Updraft can't reach its background agent. Updates may not run."), notify::Severity::Warning);
        if (was == 0 && ok) announce("agent", "back", tr("Update agent is back"), {}, notify::Severity::Info);
    });
}

void TrayController::insertUnderStatus(QAction *a) { m_menu.insertAction(m_menu.actions().value(m_menu.actions().indexOf(m_time) + 1), a); }

bool TrayController::showWhenAvailable()
{
    if (trayAvailable()) {
        show();
        return true;
    }
    m_trayWait.setInterval(kTrayCheckMs);
    connect(&m_trayWait, &QTimer::timeout, this, [this] {
        if (trayAvailable()) show();
        if (trayAvailable() || ++m_trayChecks >= kTrayChecks) m_trayWait.stop();
    });
    m_trayWait.start();
    return false;
}

void TrayController::showNotificationSettings()
{
    QDialog dlg;
    dlg.setWindowTitle(tr("Notifications"));
    auto *l = new QVBoxLayout(&dlg);
    l->addWidget(new ui_style::NotificationPrefs(&m_notifier));
    auto *close = new QDialogButtonBox(QDialogButtonBox::Close);
    connect(close, &QDialogButtonBox::rejected, &dlg, &QDialog::accept);
    l->addWidget(close);
    dlg.exec();
}

} // namespace updraft::ui
