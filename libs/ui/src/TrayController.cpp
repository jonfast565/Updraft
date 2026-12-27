#include "updraft/ui/TrayController.h"

#include "updraft/ui/MakesRoom.h"
#include "updraft/ui/MessageController.h"

#include "updraft/ui/Moments.h"
#include "updraft/ui/ProductView.h"
#include "updraft/ui/Setup.h"
#include "updraft/ui/WorkWords.h"
#include "updraft/ui_style/Icons.h"
#include "updraft/ui_style/TrayMenu.h"

#include <QAction>
#include <QJsonArray>
#include <QPainter>
#include <QPixmap>

#include <algorithm>

namespace updraft::ui
{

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
    p.drawRect(6, 6, 52, 52);

    // A template image (macOS) only has shape, not colour: the glyph must be cut out of the disc to show at all.
    if (monochrome)
    {
        p.setCompositionMode(QPainter::CompositionMode_Clear);
    }

    p.setPen(QPen(Qt::white, 6, Qt::SolidLine, Qt::SquareCap, Qt::MiterJoin));
    p.setBrush(Qt::NoBrush);

    if (s == TrayState::Working && progress >= 0)
    {
        // progress ring: a thin full track, and a thick arc clockwise from 12 o'clock for how far the job is
        QColor track(Qt::white);
        track.setAlpha(monochrome ? 255 : 90);
        p.setPen(QPen(track, 2));
        p.drawEllipse(17, 17, 30, 30);
        p.setPen(QPen(Qt::white, 7, Qt::SolidLine, Qt::FlatCap));

        const int span = int(-360 * 16 * std::clamp(progress, 0.0, 1.0));
        if (span != 0)
        {
            p.drawArc(17, 17, 30, 30, 90 * 16, span);
        }

        p.end();
        QIcon icon(pm);
        icon.setIsMask(monochrome);
        return icon;
    }

    switch (s)
    { // glyph in the disc: an up arrow (idle), arrows/dots/bang for other states
    case TrayState::Idle:
        p.drawLine(32, 44, 32, 20);
        p.drawLine(22, 29, 32, 19);
        p.drawLine(42, 29, 32, 19);
        break;
    case TrayState::UpdateAvailable:
        p.drawLine(32, 20, 32, 44);
        p.drawLine(22, 35, 32, 45);
        p.drawLine(42, 35, 32, 45);
        break;
    case TrayState::Working:
    case TrayState::Checking:
        p.drawArc(20, 20, 24, 24, 40 * 16, 270 * 16);
        break;
    case TrayState::Paused:
        p.drawLine(25, 22, 25, 42);
        p.drawLine(39, 22, 39, 42);
        break;
    case TrayState::Error:
        p.drawLine(32, 20, 32, 35);
        p.drawPoint(32, 44);
        break;
    case TrayState::Offline:
        p.drawLine(22, 22, 42, 42);
        p.drawLine(42, 22, 22, 42);
        break;
    }

    p.end();
    QIcon icon(pm);
    icon.setIsMask(monochrome); // macOS template image: adapts to light/dark menu bars
    return icon;
}

TrayController::TrayController(QtAgentClient* agent, QSettings* settings, QObject* parent)
    : QObject(parent),
      m_agent(agent),
      m_sink(&m_tray),
      m_notifier(&m_sink, settings ? settings : &m_ownSettings)
{
    for (const auto& c : notificationCategories())
    {
        m_notifier.addCategory(c);
    }

    m_status = m_menu.addAction(tr("Updraft"));
    m_status->setEnabled(false);
    m_time = m_menu.addAction(QString());
    m_time->setEnabled(false);
    m_time->setVisible(false);
    m_rights = m_menu.addAction(QString());
    m_rights->setVisible(false);
    connect(m_rights, &QAction::triggered, this, &TrayController::computerRequested);
    m_tick.setInterval(1000);
    connect(&m_tick, &QTimer::timeout, this, &TrayController::update);
    m_menu.addSeparator();
    using ui_style::Glyph;
    auto* open = m_menu.addAction(ui_style::icon(Glyph::Window), tr("Open Updraft"));
    m_software = m_menu.addAction(ui_style::icon(Glyph::Overview), tr("Get software"));
    m_software->setVisible(false);
    connect(m_software, &QAction::triggered, this, &TrayController::softwareRequested);
    m_help = m_menu.addAction(ui_style::icon(Glyph::Person), tr("Ask for help…"));
    m_help->setVisible(false);
    connect(m_help, &QAction::triggered, this, &TrayController::helpRequested);
    m_readyEnd = m_menu.addSeparator();
    m_check = m_menu.addAction(ui_style::icon(Glyph::Refresh), tr("Check for updates"));
    m_maintain = m_menu.addMenu(ui_style::icon(Glyph::Settings), tr("Change or repair"));
    m_maintain->menuAction()->setVisible(false);
    m_pause = m_menu.addAction(ui_style::icon(Glyph::Pause), tr("Pause updates"));
    m_pause->setCheckable(true);
    m_menu.addSeparator();
    connect(m_menu.addAction(ui_style::icon(Glyph::Clock), tr("History")), &QAction::triggered, this,
            &TrayController::historyRequested);
    connect(m_menu.addAction(ui_style::icon(Glyph::Computer), tr("This computer")), &QAction::triggered, this,
            &TrayController::computerRequested);
    connect(m_menu.addAction(ui_style::icon(Glyph::Settings), tr("Settings")), &QAction::triggered, this,
            &TrayController::settingsRequested);
    auto* prefs = m_menu.addAction(ui_style::icon(Glyph::Info), tr("Notifications…"));
    connect(prefs, &QAction::triggered, this, &TrayController::notificationSettingsRequested);
    m_menu.addSeparator();
    auto* quit = m_menu.addAction(ui_style::icon(Glyph::Power), tr("Quit Updraft"));
    connect(open, &QAction::triggered, this, &TrayController::openWindowRequested);
    connect(m_check, &QAction::triggered, this,
            [this]
            {
                if (m_managed)
                {
                    emit checkRequested();
                }
                else
                {
                    m_agent->checkNow();
                }
            });
    connect(m_pause, &QAction::triggered, m_agent, &QtAgentClient::setPaused);
    connect(quit, &QAction::triggered, this, &TrayController::quitRequested);
    ui_style::TrayMenu::attach(&m_tray, &m_menu,
                               [this]
                               {
                                   emit openWindowRequested();
                               });

    connect(m_agent, &QtAgentClient::connectionChanged, this, &TrayController::update);
    connect(m_agent, &QtAgentClient::statusChanged, this, &TrayController::update);
    connect(m_agent, &QtAgentClient::productsChanged, this, &TrayController::update);
    connect(m_agent, &QtAgentClient::productsChanged, this, &TrayController::updateMaintenance);
    connect(m_agent, &QtAgentClient::productsChanged, this, &TrayController::updateReady);
    connect(m_agent, &QtAgentClient::progressChanged, this, &TrayController::update);
    connectNotifications();
    connect(&m_notifier, &notify::Notifier::clicked, this,
            [this](const QString& action)
            {
                if (action != QLatin1String(MessageController::kAction))
                {
                    emit openWindowRequested();
                }
            });
    update();
}

// What waits for a person, above the rest: each leads to that product, where what's new and the buttons are.
void TrayController::updateReady()
{
    qDeleteAll(m_ready);
    m_ready.clear();

    for (const QJsonValue& v : m_agent->products())
    {
        const ProductView p(v.toObject());

        if (p.available().isEmpty() || !(p.asks() || p.updateHeld().isEmpty()) || m_ready.size() == kReady)
        {
            continue;
        }

        auto* a =
            new QAction(ui_style::icon(ui_style::Glyph::Update),
                        tr("%1 %2 is ready…").arg(p.name(), p.available()).replace(u'&', QStringLiteral("&&")), this);
        connect(a, &QAction::triggered, this,
                [this, name = p.name()]
                {
                    emit productRequested(name);
                });
        m_menu.insertAction(m_readyEnd, a);
        m_ready << a;
    }
}

// Repair installs the version that is there once more, through the agent. Change opens the product's own setup.
void TrayController::updateMaintenance()
{
    m_maintain->clear();

    for (const QJsonValue& v : m_agent->products())
    {
        const QJsonObject p = v.toObject();
        const QString name = p.value("name").toString(), version = p.value("installed").toString(),
                      dir = p.value("changeDir").toString();

        if (!p.value("repairable").toBool())
        {
            continue;
        }

        QMenu* product =
            m_maintain->addMenu(QStringLiteral("%1 %2").arg(name, version).replace(u'&', QStringLiteral("&&")));

        if (!Setup::program().isEmpty() && !dir.isEmpty())
        {
            connect(product->addAction(tr("Change…")), &QAction::triggered, this,
                    [this, dir, name]
                    {
                        change(dir, name);
                    });
        }

        connect(product->addAction(tr("Repair")), &QAction::triggered, this,
                [this, name, version]
                {
                    m_agent->install(name, version);
                });
    }

    m_maintain->menuAction()->setVisible(!m_maintain->isEmpty());
}

void TrayController::change(const QString& dir, const QString& product)
{
    if (Setup::change(dir))
    {
        return;
    }

    announce("problems", "change:" + product, tr("Could not open the setup"), tr("%1 was not changed.").arg(product),
             notify::Severity::Warning);
}

void TrayController::update()
{
    const TrayState s = m_managed ? TrayState::Idle : m_agent->trayState();
    const QJsonObject p = m_agent->progressNow();
    const QString tip = m_managed ? tr("Updraft: an administrator manages the updates")
                                  : QtAgentClient::trayTooltip(s, m_agent->status(), p);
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

    if (working && !m_tick.isActive())
    {
        m_tick.start();
    }
    else if (!working)
    {
        m_tick.stop();
    }

    m_pause->setChecked(
        m_agent->status().value(u"paused").toBool()); // not the icon's state: a failed check outranks it there
    m_pause->setEnabled(m_agent->connected());
    m_check->setEnabled(m_agent->connected() || m_managed);
}

void TrayController::setPortal(bool managed, bool software)
{
    m_software->setVisible(software);

    if (managed == m_managed)
    {
        return;
    }

    m_managed = managed;
    update();
}

void TrayController::setRights(const QString& line)
{
    m_rights->setText(line);
    m_rights->setVisible(!line.isEmpty());
}

QList<notify::NotificationCategory> TrayController::notificationCategories()
{
    return
    {
        { "updates", tr("Updates"), tr("An update is ready, scheduled or installed."), true },
        { "problems", tr("Failures and rollbacks"), tr("An update failed or was rolled back."), true },
        { "agent", tr("Agent connection"), tr("The update agent stops responding, or comes back."), true },
        {
            "desktop", tr("Remote sessions"),
            tr("Someone asks to see or control this screen, or opens a terminal or the services and logs here; how it went."),
            true
        },
        {
            "rights", tr("Administrator rights"), tr("Your time as this computer's administrator begins or ends."), true
        },
        {
            "messages", tr("Messages"),
            tr("Someone who runs this computer sends a message. An urgent one always shows."), true
        },
        { "restart", tr("Restarts"), tr("This computer is going to restart. The last warning always shows."), true }
    };
}

void TrayController::announce(const QString& category, const QString& key, const QString& title, const QString& body,
                              notify::Severity sev)
{
    m_notifier.notify({ category, key, title, body, sev, QStringLiteral("window") });
}

void TrayController::connectNotifications()
{
    using notify::Severity;
    const auto name = [](const QJsonObject& r)
    {
        return QStringLiteral("%1 %2").arg(r.value("product").toString(), r.value("version").toString());
    };

    connect(m_agent, &QtAgentClient::sessionNotice, this,
            [this](const QString& kind, const QString& text)
            {
                // each one is told, also when the last one read the same
                announce("desktop", kind + u'/' + QString::number(QDateTime::currentMSecsSinceEpoch()),
                         kind == u"manage" ? tr("Services and logs") : tr("Terminal"), text, Severity::Warning);
            });
    connect(m_agent, &QtAgentClient::approvalNeeded, this,
            [this, name](const QJsonObject& r)
            {
                if (!r.value("notify").toBool())
                {
                    return; // download-only: nobody is told
                }

                announce("updates", "ready:" + name(r), tr("Update ready"),
                         tr("%1 is ready to install. Open Updraft to see what's new.").arg(name(r)), Severity::Info);
            });
    connect(m_agent, &QtAgentClient::updateReady, this,
            [this, name](const QJsonObject& r)
            {
                if (r.value("reason").toString() == u"in-use")
                {
                    if (r.value("product").toString() == QLatin1String(MakesRoom::kProduct))
                    {
                        return; // this app: it closes itself
                    }

                    announce("updates", "open:" + name(r), tr("Update ready"),
                             tr("Close %1 to install %2.").arg(ProductView::openApplication(r), name(r)),
                             Severity::Info);
                    return;
                }

                const QDateTime at = QDateTime::fromString(r.value("installAt").toString(), Qt::ISODate);

                if (!at.isValid())
                {
                    return;
                }

                announce("updates", "scheduled:" + name(r), tr("Update scheduled"),
                         tr("%1 is downloaded and installs %2.").arg(name(r), Moments::ahead(at)), Severity::Info);
            });
    connect(m_agent, &QtAgentClient::jobFinished, this,
            [this, name](const QJsonObject& r)
            {
                const QString state = r.value("state").toString();

                if (state == u"awaiting-approval" || state == u"ready")
                {
                    return; // approvalNeeded / updateReady say it
                }

                if (r.value("ok").toBool())
                {
                    announce("updates", "done:" + name(r), tr("Update complete"), tr("%1 is installed.").arg(name(r)),
                             Severity::Info);
                    return;
                }

                if (WorkWords::stopped(r))
                {
                    return announce("updates", "stopped:" + name(r), tr("Update stopped"),
                                    tr("%1 was not installed.").arg(name(r)), Severity::Info);
                }

                const bool back = state == u"rolledback";
                announce("problems", (back ? "rolledback:" : "failed:") + name(r),
                         back ? tr("Update rolled back") : tr("Update failed"),
                         back ? tr("%1 did not work and was undone. %2").arg(name(r), r.value("error").toString())
                              : tr("%1: %2").arg(name(r), r.value("error").toString()),
                         back ? Severity::Warning : Severity::Critical);
            });
    connect(m_agent, &QtAgentClient::connectionChanged, this,
            [this](bool ok)
            {
                const int was = m_wasConnected;
                m_wasConnected = ok ? 1 : 0;

                if (was == 1 && !ok)
                {
                    announce("agent", "lost", tr("Lost the update agent"),
                             tr("Updraft can't reach its background agent. Updates may not run."),
                             notify::Severity::Warning);
                }

                if (was == 0 && ok)
                {
                    announce("agent", "back", tr("Update agent is back"), {}, notify::Severity::Info);
                }
            });
}

void TrayController::insertUnderStatus(QAction* a)
{
    m_menu.insertAction(m_menu.actions().value(m_menu.actions().indexOf(m_time) + 1), a);
}

bool TrayController::showWhenAvailable()
{
    if (trayAvailable())
    {
        show();
        return true;
    }

    m_trayWait.setInterval(kTrayCheckMs);
    connect(&m_trayWait, &QTimer::timeout, this,
            [this]
            {
                if (trayAvailable())
                {
                    show();
                }

                if (trayAvailable() || ++m_trayChecks >= kTrayChecks)
                {
                    m_trayWait.stop();
                }
            });
    m_trayWait.start();
    return false;
}

} // namespace updraft::ui
