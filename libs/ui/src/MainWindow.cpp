#include "updraft/ui/MainWindow.h"

#include "updraft/ui/AboutComputer.h"
#include "updraft/ui/DockPolicy.h"
#include "updraft/ui/UpdateForms.h"
#include "updraft/ui_style/Icons.h"
#include "updraft/ui_style/Metrics.h"

#include <QCloseEvent>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLocale>
#include <QMenuBar>
#include <QToolButton>
#include <QVBoxLayout>

#include <map>

namespace updraft::ui {

using client::TrayState;
using ui_style::Glyph;
using ui_style::Labels;
using ui_style::ListStates;
using ui_style::Metrics;
using ui_style::Tone;

MainWindow::MainWindow(QtAgentClient *agent, QWidget *parent)
    : QMainWindow(parent), m_agent(agent), m_banner(new ui_style::Banner), m_whatsNew(new WhatsNewCard), m_work(new WorkPanel(agent)),
      m_log(new JobLog), m_history(new HistoryView(agent))
{
    setWindowTitle(tr("Updraft"));
    setWindowIcon(ui_style::brandIcon());
    setMinimumSize(720, 480);
    resize(860, 620);
    m_waiting.setSingleShot(true);
    m_waiting.setInterval(10000);

    m_views = new ui_style::Views(tr("Views"));
    auto *root = new QWidget;
    auto *l = new QVBoxLayout(root);
    l->setContentsMargins(Metrics::Page, Metrics::Large, Metrics::Page, Metrics::Large);
    l->setSpacing(Metrics::Medium);
    l->addLayout(makeHeader());
    l->addWidget(m_banner);
    l->addWidget(m_views, 1);
    m_views->add(makeUpdates(), tr("Updates"));
    m_views->add(m_history, tr("History"));
    setCentralWidget(root);
    makeMenus();
    setDialogs();
    connectAgent();
    connectActions();
    connectCard();
    applyStyle();
    refreshAll();
}

QHBoxLayout *MainWindow::makeHeader()
{
    auto *logo = new QLabel;
    logo->setPixmap(ui_style::brandMark(40, devicePixelRatioF()));
    logo->setFixedSize(40, 40);
    m_subtitle = Labels::muted();
    m_badge = new ui_style::Badge;
    m_check = new QPushButton(tr("Check for updates"));
    m_pause = new QPushButton(tr("Pause updates"));
    m_moreButton = new QToolButton;
    m_moreButton->setObjectName(QStringLiteral("flat"));
    m_moreButton->setIcon(ui_style::icon(Glyph::Settings));
    m_moreButton->setAccessibleName(tr("More"));
    m_moreButton->setToolTip(tr("More"));
    m_moreButton->setPopupMode(QToolButton::InstantPopup);
    m_moreButton->setMenu(&m_more);
    auto *name = new QHBoxLayout;
    name->setSpacing(Metrics::Medium);
    name->addWidget(Labels::title(tr("Updraft")));
    name->addWidget(m_badge);
    name->addStretch(1);
    auto *words = new QVBoxLayout;
    words->setSpacing(Metrics::Tight);
    words->addLayout(name);
    words->addWidget(m_subtitle);
    auto *row = new QHBoxLayout;
    row->setSpacing(Metrics::Small);
    row->addWidget(logo);
    row->addSpacing(Metrics::Tight);
    row->addLayout(words, 1);
    for (QWidget *w : std::initializer_list<QWidget *>{m_check, m_pause, m_moreButton}) row->addWidget(w, 0, Qt::AlignVCenter);
    return row;
}

QHBoxLayout *MainWindow::makeActions()
{
    m_update = ui_style::Buttons::primary(new QPushButton);
    m_rollBack = new QPushButton(tr("Roll back…"));
    m_channel = new QPushButton;
    auto *row = new QHBoxLayout;
    row->setSpacing(Metrics::Small);
    for (QPushButton *b : {m_update, m_rollBack, m_channel}) row->addWidget(b);
    row->addStretch(1);
    return row;
}

QWidget *MainWindow::makeUpdates()
{
    m_products = new QTableWidget(0, 4);
    ui_style::Tables::prepare(m_products, tr("Products"));
    m_products->setHorizontalHeaderLabels({tr("Product"), tr("Installed"), tr("Available"), tr("Status")});
    m_products->setSelectionMode(QAbstractItemView::SingleSelection);
    m_products->setWordWrap(false);
    m_products->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
    for (const auto &[column, width] : {std::pair{1, 110}, {2, 110}, {kStatusCol, 220}}) m_products->setColumnWidth(column, width);
    m_products->setItemDelegateForColumn(kStatusCol, new ui_style::StatusBadgeDelegate(m_products, [](const QModelIndex &i) { return Tone(i.data(Qt::UserRole).toInt()); }));
    m_states = new ListStates(m_products, new ui_style::EmptyState(Glyph::Package, {}, {}));
    m_hint = Labels::muted();

    auto *page = new QWidget;
    auto *l = new QVBoxLayout(page);
    l->setContentsMargins(0, 0, 0, 0);
    l->setSpacing(Metrics::Medium);
    l->addWidget(m_work);
    l->addWidget(m_log);
    l->addWidget(m_states, 1);
    l->addWidget(m_whatsNew);
    l->addWidget(m_hint);
    l->addLayout(makeActions());
    return page;
}

// The same actions in the menu button and, where the platform has one, in the menu bar. The roles are set: macOS would
// otherwise move an action by its words.
void MainWindow::makeMenus()
{
    const auto action = [this](const QString &text, const QKeySequence &keys = {}) {
        auto *a = new QAction(text, this);
        a->setMenuRole(QAction::NoRole);
        a->setShortcut(keys);
        addAction(a);
        return a;
    };
    m_about = action(tr("About this computer"));
    m_notifications = action(tr("Notifications…"));
    m_more.addActions({m_about, m_notifications});
    connect(m_about, &QAction::triggered, this, [this] { AboutComputer(m_agent, this).exec(); });
    connect(m_notifications, &QAction::triggered, this, &MainWindow::notificationsRequested);

    QAction *check = action(tr("Check for updates"), QKeySequence::Refresh);
    connect(check, &QAction::triggered, m_check, &QPushButton::click);   // disabled with the button
    QAction *quit = action(tr("Quit Updraft"), QKeySequence::Quit);
    quit->setMenuRole(QAction::QuitRole);
    connect(quit, &QAction::triggered, this, &MainWindow::quitRequested);
    QList<QAction *> show;
    for (int i = 0; i < m_views->count(); ++i) {
        show << action(m_views->title(i), QKeySequence(Qt::CTRL | Qt::Key(Qt::Key_1 + i)));
        connect(show.last(), &QAction::triggered, this, [this, i] { m_views->show(i); });
    }
    if (!menuBar()->isNativeMenuBar()) return setMenuBar(nullptr);
    menuBar()->addMenu(tr("Updates"))->addActions({check, m_about, m_notifications, quit});
    menuBar()->addMenu(tr("View"))->addActions(show);
}

void MainWindow::setDialogs()
{
    confirm = [this](const QString &q, const QString &c, const QString &v) { return ui_style::Confirm::lossy(this, q, c, v); };
    pickTime = [this](const QString &what, const QDateTime &suggested) {
        InstallTimeForm f(what, suggested, this);
        return f.exec() == QDialog::Accepted ? f.at() : QDateTime();
    };
    pickChannel = [this](const QString &product, const QString &current) {
        ChannelForm f(product, current, this);
        return f.exec() == QDialog::Accepted ? f.channel() : QString();
    };
}

void MainWindow::connectAgent()
{
    connect(m_agent, &QtAgentClient::connectionChanged, this, &MainWindow::refreshAll);
    connect(m_agent, &QtAgentClient::statusChanged, this, &MainWindow::refreshStatus);
    connect(m_agent, &QtAgentClient::productsChanged, this, [this] { answered(); refreshProducts(); });
    connect(m_agent, &QtAgentClient::progressChanged, this, &MainWindow::refreshProgress);
    connect(m_agent, &QtAgentClient::workChanged, this, [this] { refreshBadge(); refreshStatuses(); });
    connect(m_agent, &QtAgentClient::requestFailed, this, [this](const QString &method, const QString &error) {
        answered();
        m_banner->say({failureText(method, error), Tone::Danger, QStringLiteral("request"), {}, {}});
    });
    // someone who opens the window because an update is ready finds that one; in an open window nothing moves by itself
    connect(m_agent, &QtAgentClient::approvalNeeded, this, [this](const QJsonObject &r) {
        if (!isActiveWindow()) selectProduct(r.value(u"product").toString());
    });
    connect(m_work, &WorkPanel::answered, this, [this](const QString &text, bool refused, bool pending) {
        if (!refused && !pending) return m_banner->clear(QStringLiteral("work"));   // done: the work itself says so
        m_banner->say({text, refused ? Tone::Warning : Tone::Neutral, QStringLiteral("work"), {}, {}});
    });
    connect(m_work, &WorkPanel::idle, this, [this] { m_banner->clear(QStringLiteral("work")); });
    connect(&m_waiting, &QTimer::timeout, this, &MainWindow::answered);
}

void MainWindow::connectActions()
{
    connect(m_check, &QPushButton::clicked, m_agent, &QtAgentClient::checkNow);
    connect(m_pause, &QPushButton::clicked, this, [this] { m_agent->setPaused(!m_agent->status().value(u"paused").toBool()); });
    connect(m_products, &QTableWidget::itemSelectionChanged, this, &MainWindow::refreshActions);
    connect(m_update, &QPushButton::clicked, this, [this] {
        const ProductView p = selected();
        if (!p.updateHeld().isEmpty()) return;
        asked();
        m_agent->install(p.name(), p.target());
    });
    connect(m_rollBack, &QPushButton::clicked, this, [this] {
        const ProductView p = selected();
        if (!p.rollBackHeld().isEmpty()) return;
        if (!confirm(tr("Roll %1 back to %2?").arg(p.name(), p.previous()), tr("%1 is installed now and is replaced.").arg(p.installed()), tr("Roll back"))) return;
        asked();
        m_agent->rollback(p.name(), p.previous());
    });
    connect(m_channel, &QPushButton::clicked, this, [this] {
        const ProductView p = selected();
        const QString channel = p.empty() ? QString() : pickChannel(p.name(), p.channel());
        if (!channel.isEmpty() && channel != p.channel()) m_agent->setChannel(p.name(), channel);
    });
}

void MainWindow::connectCard()
{
    connect(m_whatsNew, &WhatsNewCard::installNow, this, [this] {
        const ProductView p = selected();
        if (p.pending().value(u"reason").toString() != u"attended") return approve(QStringLiteral("now"));
        asked();
        m_agent->launchInstaller(p.name(), p.pending().value(u"version").toString());
    });
    connect(m_whatsNew, &WhatsNewCard::installInWindow, this, [this] { approve(QStringLiteral("window")); });
    connect(m_whatsNew, &WhatsNewCard::pickTime, this, &MainWindow::approveAt);
    connect(m_whatsNew, &WhatsNewCard::skipVersion, this, [this] {
        const ProductView p = selected();
        const QString version = p.pending().value(u"version").toString();
        if (!confirm(tr("Skip %1 %2?").arg(p.name(), version), tr("It is not offered again. A later version will be."), tr("Skip"))) return;
        asked();
        m_agent->skip(p.name(), version);
    });
}

void MainWindow::approve(const QString &when)
{
    const ProductView p = selected();
    if (!p.asks()) return;
    asked();
    m_agent->approve(p.name(), p.pending().value(u"version").toString(), when);
}

void MainWindow::approveAt()
{
    const ProductView p = selected();
    const QString version = p.pending().value(u"version").toString();
    const QDateTime now = QDateTime::currentDateTime();
    QDateTime start = QDateTime::fromString(p.pending().value(u"installAt").toString(), Qt::ISODate);
    if (!start.isValid() || start <= now) start = now.addSecs(3600);
    const QDateTime at = pickTime(QStringLiteral("%1 %2").arg(p.name(), version), start);
    if (!at.isValid()) return;
    asked();
    m_agent->approve(p.name(), version, at.toString(Qt::ISODate));   // the release that was asked about, whatever is selected now
}

void MainWindow::asked()
{
    m_waiting.start();
    refreshActions();
}

void MainWindow::answered()
{
    m_waiting.stop();
    refreshActions();
}

QString MainWindow::failureText(const QString &method, const QString &error)
{
    static const std::map<QString, const char *> what{
        {QStringLiteral("checkNow"), "The check did not start"}, {QStringLiteral("install"), "The install did not start"},
        {QStringLiteral("rollback"), "It was not rolled back"}, {QStringLiteral("approve"), "The update was not accepted"},
        {QStringLiteral("skip"), "The version was not skipped"}, {QStringLiteral("setChannel"), "The channel was not changed"},
        {QStringLiteral("pause"), "Updates were not paused"}, {QStringLiteral("resume"), "Updates were not resumed"},
        {QStringLiteral("launchInstaller"), "The installer did not start"}};
    const auto it = what.find(method);
    return tr("%1: %2").arg(it == what.end() ? tr("The agent refused") : tr(it->second), error);
}

// Says something new once. A refresh with the same news leaves the banner alone, also when it was dismissed.
void MainWindow::tell(const QString &key, const QString &text, Tone tone)
{
    if (m_told.value(key) == text) return;
    m_told.insert(key, text);
    m_banner->say({text, tone, key, {}, {}});
}

ProductView MainWindow::selected() const
{
    const auto rows = m_products->selectionModel()->selectedRows();
    const QJsonArray all = m_agent->products();
    return rows.isEmpty() || rows.first().row() >= all.size() ? ProductView() : ProductView(all[rows.first().row()].toObject());
}

void MainWindow::selectProduct(const QString &name)
{
    for (int r = 0; r < m_products->rowCount(); ++r)
        if (m_products->item(r, 0)->text() == name) return m_products->selectRow(r);
}

void MainWindow::refreshAll()
{
    refreshProducts();
    refreshStatus();
    refreshProgress();
}

void MainWindow::refreshStatus()
{
    const bool on = m_agent->connected();
    const QJsonObject st = m_agent->status();
    const QString checkError = st.value(u"lastCheckError").toString();
    tell(QStringLiteral("agent"), on ? QString() : tr("The update agent is not running. Start the Updraft service (updraftd) to manage software."), Tone::Danger);
    tell(QStringLiteral("check"), checkError.isEmpty() ? QString() : tr("The last check failed: %1").arg(checkError), Tone::Warning);
    m_check->setEnabled(on && !st.value(u"checking").toBool());
    m_pause->setEnabled(on);
    m_pause->setText(st.value(u"paused").toBool() ? tr("Resume updates") : tr("Pause updates"));
    const QString last = st.contains(u"lastCheck") ? HistoryView::when(HistoryView::time(st.value(u"lastCheck").toString())) : tr("never");
    m_subtitle->setText(on ? tr("Last checked: %1").arg(last) : tr("Software updates for this computer"));
    m_states->empty()->setTexts(on ? tr("No managed software yet") : tr("Waiting for the update agent"),
                                on ? tr("Products appear here once the agent has read its policy.") : tr("Software and its updates show here when the agent is running."));
    m_states->setState(m_products->rowCount() > 0 ? ListStates::State::List : on && st.isEmpty() ? ListStates::State::Loading : ListStates::State::Empty);
    refreshBadge();
    refreshActions();
}

void MainWindow::refreshBadge()
{
    const QJsonObject st = m_agent->status();
    const bool held = WorkPanel::held(WorkPanel::forJob(m_agent->work(), m_agent->progress().value(u"job").toInt(-1)));
    if (!m_agent->connected()) return m_badge->say(tr("Agent not running"), Tone::Danger);
    if (st.value(u"paused").toBool()) return m_badge->say(tr("Updates paused"), Tone::Warning);
    if (held) return m_badge->say(tr("Install paused"), Tone::Warning);
    switch (m_agent->trayState()) {
    case TrayState::Working: return m_badge->say(tr("Installing"), Tone::Accent);
    case TrayState::Checking: return m_badge->say(tr("Checking"), Tone::Accent);
    case TrayState::Error: return m_badge->say(tr("Check failed"), Tone::Warning);
    case TrayState::UpdateAvailable: return m_badge->say(tr("Updates available"), Tone::Accent);
    default: break;
    }
    if (st.contains(u"lastCheck")) m_badge->say(tr("Nothing to install"), Tone::Success);
    else m_badge->say(tr("Not checked yet"), Tone::Neutral);
}

ProductView::Status MainWindow::statusOf(const ProductView &p) const
{
    const QJsonObject now = m_agent->progress();
    if (now.isEmpty() || now.value(u"product").toString() != p.name()) return p.status();
    if (WorkPanel::held(WorkPanel::forJob(m_agent->work(), now.value(u"job").toInt(-1)))) return {tr("Install paused"), Tone::Warning};
    return {QStringLiteral("%1 %2%").arg(WorkPanel::phaseName(now.value(u"phase").toString())).arg(int(now.value(u"progress").toDouble() * 100)), Tone::Accent};
}

void MainWindow::setProductRow(int row, const ProductView &p)
{
    const auto dash = [](const QString &s) { return s.isEmpty() ? QStringLiteral("—") : s; };
    const QStringList cells{p.name(), dash(p.installed()), dash(p.available()), QString()};
    for (int c = 0; c < cells.size(); ++c) m_products->setItem(row, c, new QTableWidgetItem(cells[c]));
    m_products->item(row, 0)->setIcon(ui_style::icon(Glyph::Package));
}

// The selection stays on its product. At first it goes to one that waits for an answer.
void MainWindow::refreshProducts()
{
    const auto rows = m_products->selectionModel()->selectedRows();
    const QString was = rows.isEmpty() ? QString() : m_products->item(rows.first().row(), 0)->text();
    const QJsonArray all = m_agent->products();
    int keep = -1, waiting = -1;
    {
        QSignalBlocker block(m_products);
        m_products->clearSelection();
        m_products->setRowCount(int(all.size()));
        for (int i = 0; i < all.size(); ++i) {
            const ProductView p(all[i].toObject());
            setProductRow(i, p);
            if (p.name() == was) keep = i;
            if (waiting < 0 && p.asks()) waiting = i;
        }
        if (!all.isEmpty()) m_products->selectRow(keep >= 0 ? keep : std::max(0, waiting));
    }
    refreshStatuses();
    refreshStatus();
}

void MainWindow::refreshStatuses()
{
    const QJsonArray all = m_agent->products();
    for (int r = 0; r < m_products->rowCount() && r < all.size(); ++r) {
        const ProductView::Status s = statusOf(ProductView(all[r].toObject()));
        m_products->item(r, kStatusCol)->setText(s.text);
        m_products->item(r, kStatusCol)->setData(Qt::UserRole, int(s.tone));
    }
}

// The buttons name what they act on. With What's new on show, its Install now is the one main button.
void MainWindow::refreshActions()
{
    const ProductView p = selected();
    const bool on = m_agent->connected(), known = on && !p.empty();
    const bool waiting = m_waiting.isActive(), installing = known && m_agent->progress().value(u"product").toString() == p.name();
    const bool card = known && p.asks() && !installing;
    if (card) m_whatsNew->present(p, m_agent->status().value(u"maintenanceWindow").toBool());
    m_whatsNew->setVisible(card);
    m_whatsNew->setBusy(waiting);

    const QString name = m_update->fontMetrics().elidedText(p.name(), Qt::ElideMiddle, 180).replace(u'&', QStringLiteral("&&"));
    m_update->setText(p.empty() ? tr("Update") : p.installed().isEmpty() ? tr("Install %1").arg(name) : tr("Update %1").arg(name));
    m_channel->setText(p.channel().isEmpty() ? tr("Channel…") : tr("Channel: %1…").arg(QString(p.channel()).replace(u'&', QStringLiteral("&&"))));
    m_update->setVisible(known && !p.asks());
    m_rollBack->setVisible(known);
    m_channel->setVisible(known);
    m_update->setEnabled(known && !waiting && !installing && p.updateHeld().isEmpty());
    m_rollBack->setEnabled(known && !waiting && !installing && p.rollBackHeld().isEmpty());
    m_channel->setEnabled(known && !installing);

    QStringList why;
    if (known && !installing) why << (p.asks() ? QString() : p.updateHeld().isEmpty() ? p.detail() : p.updateHeld()) << p.rollBackHeld();
    why.removeAll(QString());
    m_hint->setText(why.join(u' '));
    m_hint->setVisible(!why.isEmpty());
}

void MainWindow::refreshProgress()
{
    const QJsonObject p = m_agent->progress();
    if (!p.isEmpty()) {
        m_waiting.stop();
        m_log->add(p.value(u"job").toInt(-1), p.value(u"phase").toString() == u"install" ? p.value(u"detail").toString() : QString());
    }
    refreshBadge();
    refreshStatuses();
    refreshActions();
}

// "Sat 02:00" within the coming week, a short date and time beyond it
QString MainWindow::friendlyAt(const QDateTime &at)
{
    const QDateTime now = QDateTime::currentDateTime();
    if (at.date() == now.date()) return tr("today %1").arg(QLocale().toString(at.time(), QLocale::ShortFormat));
    if (now.daysTo(at) >= 0 && now.daysTo(at) < 7) return QLocale().toString(at, QStringLiteral("ddd HH:mm"));
    return QLocale().toString(at, QLocale::ShortFormat);
}

void MainWindow::applyStyle()
{
    const QString sheet = ui_style::styleSheet(palette());
    if (sheet != styleSheet()) setStyleSheet(sheet);   // an unchanged sheet is left alone, so this cannot loop
}

void MainWindow::changeEvent(QEvent *e)
{
    QMainWindow::changeEvent(e);
    if (e->type() == QEvent::PaletteChange || e->type() == QEvent::ApplicationPaletteChange) applyStyle();
}

void MainWindow::showEvent(QShowEvent *e)
{
    QMainWindow::showEvent(e);
    DockPolicy::windowVisible(true);   // a Dock icon while the window is open (macOS)
}

void MainWindow::hideEvent(QHideEvent *e)
{
    QMainWindow::hideEvent(e);
    DockPolicy::windowVisible(false);
}

void MainWindow::closeEvent(QCloseEvent *e)
{
    QMainWindow::closeEvent(e);
    if (e->isAccepted()) QMetaObject::invokeMethod(this, &MainWindow::closed, Qt::QueuedConnection);   // once it is hidden
}

} // namespace updraft::ui
