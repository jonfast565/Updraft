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
#include <QCoreApplication>
#include <QFileInfo>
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

    QPainter painter(&pm);

    painter.setRenderHint(QPainter::Antialiasing);

    QColor base = monochrome ? QColor(Qt::black) : QColor("#3b82f6");

    painter.setBrush(base);
    painter.setPen(Qt::NoPen);
    painter.drawRect(6, 6, 52, 52);

    // A template image (macOS) only has shape, not colour: the glyph must be cut out of the disc to show at all.
    if (monochrome)
    {
        painter.setCompositionMode(QPainter::CompositionMode_Clear);
    }

    painter.setPen(QPen(Qt::white, 6, Qt::SolidLine, Qt::SquareCap, Qt::MiterJoin));
    painter.setBrush(Qt::NoBrush);

    if (s == TrayState::Working && progress >= 0)
    {
        TrayController::drawProgress(painter, monochrome, progress);
    }
    else
    {
        TrayController::drawGlyph(painter, s);
    }

    painter.end();

    QIcon icon(pm);

    icon.setIsMask(monochrome); // macOS template image: adapts to light/dark menu bars
    return icon;
}

void TrayController::drawProgress(QPainter& painter, bool monochrome, double progress)
{
    // progress ring: a thin full track, and a thick arc clockwise from 12 o'clock for how far the job is
    QColor track(Qt::white);

    track.setAlpha(monochrome ? 255 : 90);
    painter.setPen(QPen(track, 2));
    painter.drawEllipse(17, 17, 30, 30);
    painter.setPen(QPen(Qt::white, 7, Qt::SolidLine, Qt::FlatCap));

    const int span = int(-360 * 16 * std::clamp(progress, 0.0, 1.0));
    if (span != 0)
    {
        painter.drawArc(17, 17, 30, 30, 90 * 16, span);
    }
}

void TrayController::drawGlyph(QPainter& painter, TrayState s)
{
    switch (s)
    {
        // glyph in the disc: an up arrow (idle), arrows/dots/bang for other states
    case TrayState::Idle:
        painter.drawLine(32, 44, 32, 20);
        painter.drawLine(22, 29, 32, 19);
        painter.drawLine(42, 29, 32, 19);
        break;
    case TrayState::UpdateAvailable:
        painter.drawLine(32, 20, 32, 44);
        painter.drawLine(22, 35, 32, 45);
        painter.drawLine(42, 35, 32, 45);
        break;
    case TrayState::Working:
    case TrayState::Checking:
        painter.drawArc(20, 20, 24, 24, 40 * 16, 270 * 16);
        break;
    case TrayState::Paused:
        painter.drawLine(25, 22, 25, 42);
        painter.drawLine(39, 22, 39, 42);
        break;
    case TrayState::Error:
        painter.drawLine(32, 20, 32, 35);
        painter.drawPoint(32, 44);
        break;
    case TrayState::Offline:
        painter.drawLine(22, 22, 42, 42);
        painter.drawLine(42, 22, 22, 42);
        break;
    }
}

TrayController::TrayController(QtAgentClient* agent, QSettings* settings, QObject* parent)
    : QObject(parent),
      m_agent(agent),
      m_sink(&m_tray),
      m_notifier(&m_sink, settings ? settings : &m_ownSettings)
{
    for (const auto& category : notificationCategories())
    {
        m_notifier.addCategory(category);
    }

    addStatus();
    addSoftware();
    addUpdates();
    addPages();

    const auto openWindow = [this]
    {
        emit openWindowRequested();
    };

    ui_style::TrayMenu::attach(&m_tray, &m_menu, openWindow);

    connectAgent();
    connectNotifications();

    const auto onClicked = [this](const QString& action)
    {
        if (action != QLatin1String(MessageController::kAction))
        {
            emit openWindowRequested();
        }
    };

    connect(&m_notifier, &notify::Notifier::clicked, this, onClicked);
    update();
}

void TrayController::addStatus()
{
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
}

void TrayController::addSoftware()
{
    using ui_style::Glyph;
    auto* open = m_menu.addAction(ui_style::icon(Glyph::Window), tr("Open Updraft"));

    connect(open, &QAction::triggered, this, &TrayController::openWindowRequested);
    m_software = m_menu.addAction(ui_style::icon(Glyph::Overview), tr("Get software"));
    m_software->setVisible(false);
    connect(m_software, &QAction::triggered, this, &TrayController::softwareRequested);
    m_help = m_menu.addAction(ui_style::icon(Glyph::Person), tr("Ask for help…"));
    m_help->setVisible(false);
    connect(m_help, &QAction::triggered, this, &TrayController::helpRequested);
}

void TrayController::addUpdates()
{
    using ui_style::Glyph;

    m_readyEnd = m_menu.addSeparator();
    m_check = m_menu.addAction(ui_style::icon(Glyph::Refresh), tr("Check for updates"));
    m_maintain = m_menu.addMenu(ui_style::icon(Glyph::Settings), tr("Change or repair"));
    m_maintain->menuAction()->setVisible(false);
    m_pause = m_menu.addAction(ui_style::icon(Glyph::Pause), tr("Pause updates"));
    m_pause->setCheckable(true);
    m_menu.addSeparator();

    const auto onCheck = [this]
    {
        if (m_managed)
        {
            emit checkRequested();
        }
        else
        {
            m_agent->checkNow();
        }
    };

    connect(m_check, &QAction::triggered, this, onCheck);
    connect(m_pause, &QAction::triggered, m_agent, &QtAgentClient::setPaused);
}

void TrayController::addPages()
{
    using ui_style::Glyph;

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

    connect(quit, &QAction::triggered, this, &TrayController::quitRequested);
}

void TrayController::connectAgent()
{
    connect(m_agent, &QtAgentClient::connectionChanged, this, &TrayController::update);
    connect(m_agent, &QtAgentClient::statusChanged, this, &TrayController::update);
    connect(m_agent, &QtAgentClient::productsChanged, this, &TrayController::update);
    connect(m_agent, &QtAgentClient::productsChanged, this, &TrayController::updateMaintenance);
    connect(m_agent, &QtAgentClient::productsChanged, this, &TrayController::updateReady);
    connect(m_agent, &QtAgentClient::progressChanged, this, &TrayController::update);
    connect(m_agent, &QtAgentClient::workChanged, this, &TrayController::update);
}

// What waits for a person, above the rest: each leads to that product, where what's new and the buttons are.
void TrayController::updateReady()
{
    qDeleteAll(m_ready);
    m_ready.clear();

    for (const QJsonValue& v : m_agent->products())
    {
        const ProductView view(v.toObject());

        if (view.available().isEmpty() || !(view.asks() || view.updateHeld().isEmpty()) || m_ready.size() == kReady)
        {
            continue;
        }

        auto* qAction = new QAction(
            ui_style::icon(ui_style::Glyph::Update),
            tr("%1 %2 is ready…").arg(view.name(), view.available()).replace(u'&', QStringLiteral("&&")), this);

        auto onTriggered = [this, name = view.name()]
        {
            emit productRequested(name);
        };

        connect(qAction, &QAction::triggered, this, std::move(onTriggered));
        m_menu.insertAction(m_readyEnd, qAction);
        m_ready << qAction;
    }
}

// Repair installs the version that is there once more, through the agent. Change opens the product's own setup.
void TrayController::updateMaintenance()
{
    m_maintain->clear();

    for (const QJsonValue& v : m_agent->products())
    {
        const QJsonObject object = v.toObject();
        const QString name = object.value("name").toString();
        const QString version = object.value("installed").toString();
        const QString dir = object.value("changeDir").toString();

        if (!object.value("repairable").toBool())
        {
            continue;
        }

        QMenu* product =
            m_maintain->addMenu(QStringLiteral("%1 %2").arg(name, version).replace(u'&', QStringLiteral("&&")));

        if (!Setup::program().isEmpty() && !dir.isEmpty())
        {
            auto onTriggered = [this, dir, name]
            {
                change(dir, name);
            };

            connect(product->addAction(tr("Change…")), &QAction::triggered, this, std::move(onTriggered));
        }

        auto goOn = [this, name, version]
        {
            m_agent->install(name, version);
        };

        connect(product->addAction(tr("Repair")), &QAction::triggered, this, std::move(goOn));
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
    const WorkWords::Files files = WorkWords::files(m_agent->work());
    const TrayState own = m_managed ? TrayState::Idle : m_agent->trayState();
    const bool moving = files.running > 0 && own != TrayState::Working; // an install goes before
    const TrayState state = moving ? TrayState::Working : own;
    const QJsonObject progressNow = m_agent->progressNow();
    const QString tip = moving      ? tr("Updraft: working on files, %1%").arg(int(files.progress * 100))
                        : m_managed ? tr("Updraft: an administrator manages the updates")
                                    : QtAgentClient::trayTooltip(state, m_agent->status(), progressNow);
#ifdef Q_OS_MACOS
    constexpr bool mono = true;
#else
    constexpr bool mono = false;
#endif
    const bool working = state == TrayState::Working && !progressNow.isEmpty();

    m_tray.setIcon(iconFor(state, mono,
                           moving    ? files.progress
                           : working ? progressNow.value("progress").toDouble()
                                     : -1));
    m_tray.setToolTip(tip);
    m_status->setText(tip);
    m_time->setText(QtAgentClient::progressTimeText(progressNow));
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

    const bool isChecking = m_isChecking || m_agent->status().value(u"checking").toBool();

    m_check->setText(isChecking ? tr("Checking for updates") : tr("Check for updates"));
    m_check->setEnabled((m_agent->connected() || m_managed) && !isChecking);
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

void TrayController::setChecking(bool on)
{
    if (on == m_isChecking)
    {
        return;
    }

    m_isChecking = on;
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
        {
            "updates", tr("Updates"), tr("A notice when an update is ready, is planned for later or was installed."),
            true
        },
        {
            "problems", tr("Failures and rollbacks"),
            tr("A notice when an update failed, or when the version from before was put back."), true
        },
        {
            "agent", tr("Agent connection"),
            tr("A notice when the updater on this computer stops answering, and when it is back. Without it no updates come."),
            true
        },
        {
            "desktop", tr("Remote sessions"),
            tr("A notice when someone from your fleet asks for this screen, or opens a terminal, the files or the services and logs here, and how that ended."),
            true
        },
        {
            "rights", tr("Administrator rights"),
            tr("A notice when your time as this computer's administrator begins, is nearly over or ends."), true
        },
        {
            "messages", tr("Messages"),
            tr("A notice when the people who look after this computer send a message. An urgent one shows even when this is off."),
            true
        },
        {
            "restart", tr("Restarts"),
            tr("A notice when this computer is going to restart, with the time left. The last warning shows even when this is off."),
            true
        }
    };
}

void TrayController::announce(const QString& category, const QString& key, const QString& title, const QString& body,
                              notify::Severity sev)
{
    m_notifier.notify({ category, key, title, body, sev, QStringLiteral("window") });
}

void TrayController::connectNotifications()
{
    connect(m_agent, &QtAgentClient::sessionNotice, this, &TrayController::onSessionNotice);
    connect(m_agent, &QtAgentClient::approvalNeeded, this, &TrayController::onApprovalNeeded);
    connect(m_agent, &QtAgentClient::updateReady, this, &TrayController::onUpdateReady);
    connect(m_agent, &QtAgentClient::jobFinished, this, &TrayController::onJobFinished);
    connect(m_agent, &QtAgentClient::connectionChanged, this, &TrayController::onConnectionChanged);
}

QString TrayController::nameOf(const QJsonObject& release)
{
    return QStringLiteral("%1 %2").arg(release.value("product").toString(), release.value("version").toString());
}

void TrayController::onSessionNotice(const QString& kind, const QString& text)
{
    // each one is told, also when the last one read the same
    announce("desktop", kind + u'/' + QString::number(QDateTime::currentMSecsSinceEpoch()),
             kind == u"files"    ? tr("Files")
             : kind == u"manage" ? tr("Services and logs")
                                 : tr("Terminal"),
             text, notify::Severity::Warning);
}

void TrayController::onApprovalNeeded(const QJsonObject& release)
{
    if (!release.value("notify").toBool())
    {
        return; // download-only: nobody is told
    }

    announce("updates", "ready:" + nameOf(release), tr("Update ready"),
             tr("%1 is ready to install. Open Updraft to see what's new.").arg(nameOf(release)),
             notify::Severity::Info);
}

void TrayController::onUpdateReady(const QJsonObject& release)
{
    if (release.value("reason").toString() == u"in-use")
    {
        const QString open = release.value("app").toString();
        const bool mine = QFileInfo(open).canonicalFilePath() ==
                          QFileInfo(QCoreApplication::applicationFilePath()).canonicalFilePath();
        if (release.value("product").toString() == QLatin1String(MakesRoom::kProduct) || mine)
        {
            return; // this app: it closes itself
        }

        announce("updates", "open:" + nameOf(release), tr("Update ready"),
                 tr("Close %1 to install %2.").arg(ProductView::openApplication(release), nameOf(release)),
                 notify::Severity::Info);
        return;
    }

    const QDateTime at = QDateTime::fromString(release.value("installAt").toString(), Qt::ISODate);

    if (!at.isValid())
    {
        return;
    }

    announce("updates", "scheduled:" + nameOf(release), tr("Update scheduled"),
             tr("%1 is downloaded and installs %2.").arg(nameOf(release), Moments::ahead(at)), notify::Severity::Info);
}

void TrayController::onJobFinished(const QJsonObject& job)
{
    using notify::Severity;
    const QString state = job.value("state").toString();

    if (state == u"awaiting-approval" || state == u"ready")
    {
        return; // approvalNeeded / updateReady say it
    }

    const QString name = nameOf(job);

    if (job.value("ok").toBool())
    {
        announce("updates", "done:" + name, tr("Update complete"), tr("%1 is installed.").arg(name), Severity::Info);
        return;
    }

    if (WorkWords::stopped(job))
    {
        return announce("updates", "stopped:" + name, tr("Update stopped"), tr("%1 was not installed.").arg(name),
                        Severity::Info);
    }

    const bool back = state == u"rolledback";

    announce("problems", (back ? "rolledback:" : "failed:") + name,
             back ? tr("Update rolled back") : tr("Update failed"),
             back ? tr("%1 did not work and was undone. %2").arg(name, job.value("error").toString())
                  : tr("%1: %2").arg(name, job.value("error").toString()),
             back ? Severity::Warning : Severity::Critical);
}

void TrayController::onConnectionChanged(bool isConnected)
{
    const int was = m_wasConnected;

    m_wasConnected = isConnected ? 1 : 0;

    if (was == 1 && !isConnected)
    {
        announce("agent", "lost", tr("Lost the update agent"),
                 tr("Updraft can't reach its background agent. Updates may not run."), notify::Severity::Warning);
    }

    if (was == 0 && isConnected)
    {
        announce("agent", "back", tr("Update agent is back"), {}, notify::Severity::Info);
    }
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

    const auto onTimeout = [this]
    {
        if (trayAvailable())
        {
            show();
        }

        if (trayAvailable() || ++m_trayChecks >= kTrayChecks)
        {
            m_trayWait.stop();
        }
    };

    connect(&m_trayWait, &QTimer::timeout, this, onTimeout);
    m_trayWait.start();
    return false;
}

} // namespace updraft::ui
