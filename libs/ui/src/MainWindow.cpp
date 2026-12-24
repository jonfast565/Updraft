#include "updraft/ui/MainWindow.h"
#include "updraft/base/Progress.h"
#include "updraft/qt_convert/QtText.h"
#include "updraft/ui/DockPolicy.h"
#include <QLocale>
#include <QDesktopServices>
#include <QTextBrowser>
#include <QRegularExpression>
#include "updraft/ui_style/Icons.h"
#include "updraft/ui_style/Theme.h"

#include <QDateTime>
#include <QEvent>
#include <QFontDatabase>
#include <QFormLayout>
#include <QHeaderView>
#include <QDateTimeEdit>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFileInfo>
#include <QInputDialog>
#include <QMessageBox>
#include <QPainter>
#include <QTabBar>
#include <QTabWidget>
#include <QVBoxLayout>

namespace updraft::ui {

using updraft::QtText;
using ui_style::Glyph;
using ui_style::Tone;

namespace {
QTableWidget *makeTable(const QStringList &headers)
{
    auto *t = new QTableWidget(0, headers.size());
    t->setHorizontalHeaderLabels(headers);
    t->setEditTriggers(QAbstractItemView::NoEditTriggers);
    t->setSelectionBehavior(QAbstractItemView::SelectRows);
    t->setSelectionMode(QAbstractItemView::SingleSelection);
    t->horizontalHeader()->setStretchLastSection(true);
    t->horizontalHeader()->setDefaultAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    t->horizontalHeader()->setHighlightSections(false);
    t->verticalHeader()->hide();
    t->verticalHeader()->setDefaultSectionSize(38);
    t->setShowGrid(false);
    t->setAlternatingRowColors(true);
    t->setWordWrap(false);
    t->setFrameShape(QFrame::NoFrame);
    return t;
}
void setRow(QTableWidget *t, int row, const QStringList &cells)
{
    for (int c = 0; c < cells.size(); ++c) t->setItem(row, c, new QTableWidgetItem(cells[c]));
}

constexpr int kProgressCol = 5;   // products table
constexpr int kStateCol = 4;
constexpr int kNoteCol = 6;

QString phaseName(const QString &phase)
{
    if (phase == u"resolve") return QObject::tr("Looking up the release");
    if (phase == u"download") return QObject::tr("Downloading");
    if (phase == u"preflight") return QObject::tr("Checking disk space");
    if (phase == u"install") return QObject::tr("Installing");
    if (phase == u"health") return QObject::tr("Health check");
    return phase;
}

QProgressBar *cellBar(QTableWidget *t, int row, int col)
{
    auto *b = qobject_cast<QProgressBar *>(t->cellWidget(row, col));
    if (!b) {
        b = new QProgressBar;
        b->setObjectName(QStringLiteral("cellBar"));
        b->setRange(0, 1000);
        t->setCellWidget(row, col, b);
    }
    return b;
}

// ISO time from the agent, shown in local time; today's times without the date.
QString friendlyTime(const QString &iso, bool seconds)
{
    QDateTime t = QDateTime::fromString(iso, Qt::ISODateWithMs);
    if (!t.isValid()) t = QDateTime::fromString(iso, Qt::ISODate);
    if (!t.isValid()) return iso;
    t = t.toLocalTime();
    const QString clock = seconds ? QStringLiteral("HH:mm:ss") : QStringLiteral("HH:mm");
    return t.date() == QDate::currentDate() ? t.toString(clock) : t.toString(QStringLiteral("yyyy-MM-dd ") + clock);
}

QLabel *mutedLabel(const QString &text = {})
{
    auto *l = new QLabel(text);
    l->setProperty("muted", true);
    return l;
}

// Drawn over an empty products table: an icon and two lines. Ignores the mouse.
class EmptyState : public QWidget {
public:
    explicit EmptyState(QWidget *viewport) : QWidget(viewport)
    {
        setAttribute(Qt::WA_TransparentForMouseEvents);
        viewport->installEventFilter(this);
        resize(viewport->size());
    }
    void setText(const QString &title, const QString &detail) { m_title = title; m_detail = detail; update(); }

protected:
    bool eventFilter(QObject *o, QEvent *e) override
    {
        if (e->type() == QEvent::Resize) resize(static_cast<QWidget *>(o)->size());
        return false;
    }
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const QColor muted = ui_style::mutedText(palette());
        const QPoint c = rect().center() - QPoint(0, 18);
        const QRectF disc(c.x() - 30, c.y() - 44, 60, 60);
        p.setPen(Qt::NoPen);
        p.setBrush(ui_style::hairline(palette()));
        p.drawEllipse(disc);
        p.drawPixmap(disc.center() - QPointF(16, 16), ui_style::glyphPixmap(Glyph::Package, 32, muted, devicePixelRatioF()));
        QFont f = font();
        f.setWeight(QFont::DemiBold);
        f.setPointSizeF(f.pointSizeF() * 1.08);
        p.setFont(f);
        p.setPen(palette().color(QPalette::WindowText));
        p.drawText(QRect(0, c.y() + 26, width(), 22), Qt::AlignCenter, m_title);
        p.setFont(font());
        p.setPen(muted);
        p.drawText(QRect(20, c.y() + 50, width() - 40, 40), Qt::AlignHCenter | Qt::AlignTop | Qt::TextWordWrap, m_detail);
    }

private:
    QString m_title, m_detail;
};
} // namespace

MainWindow::MainWindow(QtAgentClient *agent, QWidget *parent) : QMainWindow(parent), m_agent(agent)
{
    setWindowTitle(tr("Updraft"));
    setWindowIcon(ui_style::brandIcon());
    resize(920, 600);
    auto *root = new QWidget;
    auto *lay = new QVBoxLayout(root);
    lay->setContentsMargins(20, 16, 20, 16);
    lay->setSpacing(12);

    // --- Header: brand, what this is, and a connection chip
    auto *header = new QHBoxLayout;
    header->setSpacing(12);
    auto *logo = new QLabel;
    logo->setPixmap(ui_style::brandMark(40, devicePixelRatioF()));
    logo->setFixedSize(40, 40);
    auto *titles = new QVBoxLayout;
    titles->setSpacing(0);
    auto *title = new QLabel(tr("Updraft"));
    title->setObjectName(QStringLiteral("title"));
    m_subtitle = mutedLabel();
    titles->addWidget(title);
    titles->addWidget(m_subtitle);
    // the pill is a frame around the label: a QLabel's own rounded background is not drawn by every style (Fusion)
    m_chipFrame = new QFrame;
    m_chipFrame->setObjectName(QStringLiteral("chip"));
    auto *chl = new QHBoxLayout(m_chipFrame);
    chl->setContentsMargins(10, 3, 11, 3);
    m_chip = new QLabel;
    chl->addWidget(m_chip);
    header->addWidget(logo);
    header->addLayout(titles, 1);
    header->addWidget(m_chipFrame, 0, Qt::AlignVCenter);
    lay->addLayout(header);

    // --- Banner: a call-out with an icon, for an agent that is down or a request that failed
    m_bannerFrame = new QFrame;
    m_bannerFrame->setObjectName(QStringLiteral("callout"));
    auto *bl = new QHBoxLayout(m_bannerFrame);
    bl->setContentsMargins(12, 9, 12, 9);
    bl->setSpacing(10);
    m_bannerIcon = new QLabel;
    m_bannerIcon->setFixedSize(18, 18);
    m_banner = new QLabel;
    m_banner->setWordWrap(true);
    m_banner->setTextInteractionFlags(Qt::TextSelectableByMouse);
    bl->addWidget(m_bannerIcon, 0, Qt::AlignTop);
    bl->addWidget(m_banner, 1);
    lay->addWidget(m_bannerFrame);

    m_tabs = new QTabWidget;
    m_tabs->setDocumentMode(true);
    m_tabs->tabBar()->setDrawBase(false);   // the macOS style fills it with a fixed grey, a heavy band in light mode
    m_tabs->setIconSize(QSize(16, 16));
    lay->addWidget(m_tabs, 1);

    // --- Software tab: actions, products, live progress, details
    auto *sw = new QWidget;
    auto *swl = new QVBoxLayout(sw);
    swl->setContentsMargins(0, 14, 0, 0);
    swl->setSpacing(12);
    auto *row = new QHBoxLayout;
    row->setSpacing(8);
    m_update = new QPushButton(ui_style::icon(Glyph::Update, Qt::white), tr("Update now"));
    m_update->setObjectName(QStringLiteral("primary"));
    m_rollback = new QPushButton(ui_style::icon(Glyph::Rollback), tr("Roll back…"));
    m_channel = new QPushButton(ui_style::icon(Glyph::Channel), tr("Change channel…"));
    m_check = new QPushButton(ui_style::icon(Glyph::Refresh), tr("Check now"));
    m_pause = new QPushButton(ui_style::icon(Glyph::Pause), tr("Pause updates"));
    m_pause->setCheckable(true);
    for (auto *b : {m_update, m_rollback, m_channel, m_check, m_pause}) { b->setIconSize(QSize(16, 16)); b->setCursor(Qt::PointingHandCursor); }
    for (auto *b : {m_update, m_rollback, m_channel}) row->addWidget(b);
    row->addStretch(1);
    row->addWidget(m_check);
    row->addWidget(m_pause);
    swl->addLayout(row);

    // What's new: a release that is downloaded and waits for approval (install_mode "ask"), with its notes
    m_whatsNew = new QFrame;
    m_whatsNew->setObjectName(QStringLiteral("card"));
    {
        auto *wl = new QVBoxLayout(m_whatsNew);
        wl->setContentsMargins(14, 12, 14, 12);
        wl->setSpacing(8);
        m_whatsNewTitle = new QLabel;
        m_whatsNewTitle->setObjectName(QStringLiteral("sectionTitle"));
        m_whatsNewInfo = new QLabel;
        m_whatsNewInfo->setProperty("muted", true);
        m_whatsNewInfo->setWordWrap(true);
        m_notes = new QTextBrowser;
        m_notes->setObjectName(QStringLiteral("notes"));
        m_notes->setOpenLinks(false);              // links go through openLink (http/https/mailto only)
        m_notes->setMaximumHeight(170);
        m_notes->setFrameShape(QFrame::NoFrame);
        m_notes->viewport()->setAutoFillBackground(false);
        m_notes->setStyleSheet(QStringLiteral("QTextBrowser#notes { background: transparent; }"));
        auto *bl = new QHBoxLayout;
        bl->setSpacing(8);
        m_installNow = new QPushButton(ui_style::icon(Glyph::Update, Qt::white), tr("Install now"));
        m_installNow->setObjectName(QStringLiteral("primary"));
        m_tonight = new QPushButton(tr("Install tonight"));
        m_tonight->setToolTip(tr("Install in the next maintenance window"));
        m_installAt = new QPushButton(tr("Install at…"));
        m_installAt->setToolTip(tr("Pick a date and time to install this update"));
        m_skip = new QPushButton(tr("Skip this version"));
        for (auto *b : {m_installNow, m_tonight, m_installAt, m_skip}) { b->setIconSize(QSize(16, 16)); b->setCursor(Qt::PointingHandCursor); bl->addWidget(b); }
        bl->addStretch(1);
        wl->addWidget(m_whatsNewTitle);
        wl->addWidget(m_whatsNewInfo);
        wl->addWidget(m_notes);
        wl->addLayout(bl);
    }
    m_whatsNew->hide();
    swl->addWidget(m_whatsNew);

    m_products = makeTable({tr("Product"), tr("Installed"), tr("Target"), tr("Channel"), tr("State"), tr("Progress"), tr("Note")});
    // the product name takes the slack; the other columns keep their size, so nothing scrolls sideways
    m_products->horizontalHeader()->setStretchLastSection(false);
    m_products->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
    const int widths[] = {0, 84, 84, 84, 160, 160, 170};
    for (int c = 1; c < 7; ++c) m_products->setColumnWidth(c, widths[c]);
    m_products->setItemDelegateForColumn(kStateCol, new ui_style::StatusBadgeDelegate(m_products));
    m_products->setItemDelegateForColumn(kNoteCol, new ui_style::StatusBadgeDelegate(m_products, [](const QModelIndex &i) {
        const Tone t = ui_style::toneForStatus(i.data().toString());
        return t == Tone::Accent || t == Tone::Warning ? t : Tone::None;   // only news is a badge; other notes are plain text
    }));
    swl->addWidget(m_products, 1);
    m_empty = new EmptyState(m_products->viewport());

    // live progress: what is happening, the overall bar with Cancel, the current phase's bar, elapsed time / time left
    m_progressCard = new QFrame;
    m_progressCard->setObjectName(QStringLiteral("card"));
    auto *pcl = new QVBoxLayout(m_progressCard);
    pcl->setContentsMargins(14, 12, 14, 12);
    pcl->setSpacing(8);
    m_progressLabel = new QLabel;
    m_progressLabel->setWordWrap(true);
    m_cancel = new QPushButton(ui_style::icon(Glyph::Cancel), tr("Cancel"));
    m_cancel->setIconSize(QSize(14, 14));
    m_pauseWork = new QPushButton(ui_style::icon(Glyph::Pause), tr("Pause"));
    m_resumeWork = new QPushButton(ui_style::icon(Glyph::Play), tr("Resume"));
    m_pauseWork->setAccessibleName(tr("Pause this install"));
    m_resumeWork->setAccessibleName(tr("Resume this install"));
    m_pauseWork->setToolTip(tr("Hold the install at its next safe point"));
    auto *top = new QHBoxLayout;
    top->addWidget(m_progressLabel, 1);
    for (auto *b : {m_pauseWork, m_resumeWork}) { b->setIconSize(QSize(14, 14)); top->addWidget(b, 0, Qt::AlignTop); }
    top->addWidget(m_cancel, 0, Qt::AlignTop);
    m_bar = new QProgressBar;
    m_bar->setRange(0, 1000);
    m_bar->setFormat(QStringLiteral("%p%"));
    m_bar->setTextVisible(false);   // the percentages are spelled out in the time line (macOS draws no text on bars)
    m_phaseBar = new QProgressBar;
    m_phaseBar->setRange(0, 1000);
    m_phaseBar->setTextVisible(false);
    m_phaseBar->setMaximumHeight(4);
    m_timeLabel = mutedLabel();
    pcl->addLayout(top);
    pcl->addWidget(m_bar);
    pcl->addWidget(m_phaseBar);
    pcl->addWidget(m_timeLabel);
    swl->addWidget(m_progressCard);

    m_detailsToggle = new QToolButton;
    m_detailsToggle->setObjectName(QStringLiteral("flat"));
    m_detailsToggle->setCheckable(true);
    m_detailsToggle->setIcon(ui_style::icon(Glyph::Details));
    m_detailsToggle->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    m_detailsToggle->setText(tr("Show details"));
    m_details = new QPlainTextEdit;
    m_details->setObjectName(QStringLiteral("log"));
    m_details->setReadOnly(true);
    m_details->setMaximumBlockCount(2000);
    m_details->setPlaceholderText(tr("Details"));
    m_details->setMaximumHeight(130);
    m_details->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
    swl->addWidget(m_detailsToggle, 0, Qt::AlignLeft);
    swl->addWidget(m_details);
    m_tabs->addTab(sw, ui_style::icon(Glyph::Package), tr("Software"));

    // --- History tab
    m_history = makeTable({tr("Time"), tr("Level"), tr("Product"), tr("Message")});
    m_history->setColumnWidth(0, 170);
    m_history->setColumnWidth(1, 110);
    m_history->setColumnWidth(2, 140);
    m_history->setItemDelegateForColumn(1, new ui_style::StatusBadgeDelegate(m_history, [](const QModelIndex &i) {
        const QString l = i.data().toString().toLower();
        return l.startsWith(u"err") ? Tone::Danger : l.startsWith(u"warn") ? Tone::Warning : Tone::Neutral;
    }));
    auto *hw = new QWidget;
    auto *hl = new QVBoxLayout(hw);
    hl->setContentsMargins(0, 14, 0, 0);
    hl->addWidget(m_history);
    m_tabs->addTab(hw, ui_style::icon(Glyph::Clock), tr("History"));

    // --- Activity tab: each install/update/rollback, how long it took and how far it got
    m_jobs = makeTable({tr("Started"), tr("Product"), tr("Action"), tr("Version"), tr("Result"), tr("Duration"), tr("Progress")});
    m_jobs->horizontalHeader()->setStretchLastSection(false);
    m_jobs->horizontalHeader()->setSectionResizeMode(3, QHeaderView::Stretch);
    const int jw[] = {160, 120, 84, 0, 130, 80, 150};
    for (int c = 0; c < 7; ++c) if (jw[c]) m_jobs->setColumnWidth(c, jw[c]);
    m_jobs->setItemDelegateForColumn(4, new ui_style::StatusBadgeDelegate(m_jobs));
    auto *jwid = new QWidget;
    auto *jl = new QVBoxLayout(jwid);
    jl->setContentsMargins(0, 14, 0, 0);
    jl->setSpacing(12);
    m_workPanel = new WorkPanel(m_agent);
    jl->addWidget(m_workPanel);
    jl->addWidget(m_jobs, 1);
    m_tabs->addTab(jwid, ui_style::icon(Glyph::Activity), tr("Activity"));

    // --- Agent tab: the machine's facts as a form
    auto *aw = new QWidget;
    auto *al = new QVBoxLayout(aw);
    al->setContentsMargins(0, 14, 0, 0);
    auto *card = new QFrame;
    card->setObjectName(QStringLiteral("card"));
    auto *cl = new QVBoxLayout(card);
    cl->setContentsMargins(18, 16, 18, 16);
    cl->setSpacing(12);
    auto *agentTitle = new QLabel(tr("Update agent"));
    agentTitle->setObjectName(QStringLiteral("sectionTitle"));
    cl->addWidget(agentTitle);
    m_info = mutedLabel();
    m_info->setWordWrap(true);
    cl->addWidget(m_info);
    m_facts = new QWidget;
    auto *form = new QFormLayout(m_facts);
    form->setContentsMargins(0, 0, 0, 0);
    form->setHorizontalSpacing(24);
    form->setVerticalSpacing(10);
    form->setLabelAlignment(Qt::AlignLeft);
    for (QLabel **v : {&m_machine, &m_platform, &m_serial, &m_lastCheck, &m_updates}) {
        *v = new QLabel;
        (*v)->setTextInteractionFlags(Qt::TextSelectableByMouse);
    }
    m_machine->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
    form->addRow(mutedLabel(tr("Machine")), m_machine);
    form->addRow(mutedLabel(tr("Platform")), m_platform);
    form->addRow(mutedLabel(tr("Policy serial")), m_serial);
    form->addRow(mutedLabel(tr("Last check")), m_lastCheck);
    form->addRow(mutedLabel(tr("Updates")), m_updates);
    cl->addWidget(m_facts);
    al->addWidget(card);
    al->addStretch(1);
    m_tabs->addTab(aw, ui_style::icon(Glyph::Computer), tr("Agent"));
    setCentralWidget(root);

    connect(m_update, &QPushButton::clicked, this, &MainWindow::onUpdate);
    connect(m_rollback, &QPushButton::clicked, this, &MainWindow::onRollback);
    connect(m_channel, &QPushButton::clicked, this, &MainWindow::onChannel);
    connect(m_check, &QPushButton::clicked, m_agent, &QtAgentClient::checkNow);
    connect(m_pause, &QPushButton::clicked, m_agent, &QtAgentClient::setPaused);
    connect(m_cancel, &QPushButton::clicked, this, [this] { m_agent->cancel(m_agent->progress().value("job").toInt(-1)); });
    const auto liveWork = [this] { return WorkPanel::forJob(m_agent->work(), m_agent->progress().value("job").toInt(-1)); };
    connect(m_pauseWork, &QPushButton::clicked, this, [this, liveWork] { m_workPanel->request(QStringLiteral("pause"), liveWork()); });
    connect(m_resumeWork, &QPushButton::clicked, this, [this, liveWork] { m_workPanel->request(QStringLiteral("resume"), liveWork()); });
    connect(m_workPanel, &WorkPanel::answered, this, [this](const QString &text, bool refused) {
        m_notice = text;
        m_noticeTone = int(refused ? Tone::Warning : Tone::Accent);
        refreshConnection();
    });
    connect(m_agent, &QtAgentClient::workChanged, this, [this] {
        if (m_agent->work().isEmpty() && !m_notice.isEmpty()) { m_notice.clear(); refreshConnection(); }
        refreshWorkButtons();
        refreshJobs();   // a paused job says so there too
    });
    connect(m_detailsToggle, &QToolButton::toggled, this, &MainWindow::refreshDetails);
    auto approve = [this](const QString &when) {
        QString product;
        const QJsonObject p = pendingRelease(&product);
        if (!product.isEmpty()) m_agent->approve(product, p.value(u"version").toString(), when);
    };
    connect(m_installNow, &QPushButton::clicked, this, [this, approve] {
        QString product;
        const QJsonObject p = pendingRelease(&product);
        if (!product.isEmpty() && p.value(u"reason").toString() == u"attended") m_agent->launchInstaller(product, p.value(u"version").toString());
        else approve(QStringLiteral("now"));
    });
    connect(m_tonight, &QPushButton::clicked, this, [approve] { approve(QStringLiteral("window")); });
    connect(m_installAt, &QPushButton::clicked, this, [this] {
        QString product;
        const QJsonObject p = pendingRelease(&product);
        if (product.isEmpty() || !pickTime) return;
        QDateTime start = QDateTime::fromString(p.value(u"installAt").toString(), Qt::ISODate);
        if (!start.isValid() || start < QDateTime::currentDateTime()) start = QDateTime::currentDateTime().addSecs(3600);
        const QDateTime at = pickTime(tr("Install %1 %2").arg(product, p.value(u"version").toString()), start);
        if (at.isValid()) m_agent->approve(product, p.value(u"version").toString(), at.toString(Qt::ISODate));
    });
    connect(m_skip, &QPushButton::clicked, this, [this] {
        QString product;
        const QJsonObject p = pendingRelease(&product);
        if (!product.isEmpty()) m_agent->skip(product, p.value(u"version").toString());
    });
    openLink = [](const QUrl &u) { QDesktopServices::openUrl(u); };
    connect(m_notes, &QTextBrowser::anchorClicked, this, [this](const QUrl &u) {
        static const QStringList kSafe = {"http", "https", "mailto"};
        if (kSafe.contains(u.scheme().toLower()) && openLink) openLink(u);
    });
    connect(m_products, &QTableWidget::itemSelectionChanged, this, &MainWindow::refreshWhatsNew);
    connect(m_agent, &QtAgentClient::statusChanged, this, &MainWindow::refreshWhatsNew);
    connect(m_agent, &QtAgentClient::requestFailed, this, [this](const QString &m, const QString &e) { showBanner(tr("%1 failed: %2").arg(m, e), int(Tone::Danger)); });
    connect(m_agent, &QtAgentClient::connectionChanged, this, &MainWindow::refreshConnection);
    connect(m_agent, &QtAgentClient::statusChanged, this, &MainWindow::refreshConnection);
    connect(m_agent, &QtAgentClient::productsChanged, this, &MainWindow::refreshProducts);
    connect(m_agent, &QtAgentClient::progressChanged, this, &MainWindow::refreshProgress);
    connect(m_agent, &QtAgentClient::historyChanged, this, &MainWindow::refreshHistory);
    connect(m_agent, &QtAgentClient::jobsChanged, this, &MainWindow::refreshJobs);
    m_tick.setInterval(1000);
    connect(&m_tick, &QTimer::timeout, this, &MainWindow::tick);
    connect(m_products, &QTableWidget::itemSelectionChanged, this, &MainWindow::refreshConnection);

    pickTime = [this](const QString &title, const QDateTime &suggested) {
        QDialog d(this);
        d.setWindowTitle(title);
        auto *l = new QVBoxLayout(&d);
        l->addWidget(new QLabel(tr("Install at this date and time (your local time):")));
        auto *edit = new QDateTimeEdit(suggested);
        edit->setCalendarPopup(true);
        edit->setDisplayFormat(QStringLiteral("yyyy-MM-dd HH:mm"));
        edit->setMinimumDateTime(QDateTime::currentDateTime());
        l->addWidget(edit);
        auto *box = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
        connect(box, &QDialogButtonBox::accepted, &d, &QDialog::accept);
        connect(box, &QDialogButtonBox::rejected, &d, &QDialog::reject);
        l->addWidget(box);
        return d.exec() == QDialog::Accepted ? edit->dateTime() : QDateTime();
    };
    pickVersion = [this](const QString &title, const QString &label, const QStringList &items, const QString &current) {
        bool ok = false;
        const QString v = QInputDialog::getItem(this, title, label, items, std::max(0, int(items.indexOf(current))), true, &ok);
        return ok ? v.trimmed() : QString();
    };
    applyStyle();
    refreshConnection();
    refreshProducts();
    refreshProgress();
    refreshHistory();
    refreshJobs();
}

// The style sheet and the tinted pieces are built from the palette, so they are redone when it changes (light ↔ dark).
void MainWindow::applyStyle()
{
    if (m_styling) return;
    m_styling = true;
    const QPalette pal = palette();
    setStyleSheet(ui_style::styleSheet(pal));
    ui_style::Callout::apply(m_bannerFrame, Tone(m_bannerTone));
    m_bannerIcon->setPixmap(ui_style::glyphPixmap(Tone(m_bannerTone) == Tone::Danger ? Glyph::Alert : Glyph::Info, 18,
                                                  ui_style::toneColor(Tone(m_bannerTone), pal), devicePixelRatioF()));
    const QColor c = ui_style::toneColor(Tone(m_chipTone), pal);
    QColor bg = c;
    bg.setAlphaF(ui_style::isDark(pal) ? 0.18f : 0.12f);
    m_chipFrame->setStyleSheet(QStringLiteral("QFrame#chip { background: %2; border: 1px solid %3; border-radius: 9px; }"   // under half the height: Qt draws larger radii square
                                              "QFrame#chip QLabel { color: %1; background: transparent; font-weight: 600; }")
                              .arg(ui_style::css(c), ui_style::css(bg), ui_style::css(QColor(c.red(), c.green(), c.blue(), 60))));
    m_styling = false;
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

void MainWindow::showBanner(const QString &text, int tone)
{
    m_banner->setText(text);
    if (tone != m_bannerTone) { m_bannerTone = tone; applyStyle(); }
    m_bannerFrame->setVisible(!text.isEmpty());
}

QString MainWindow::selectedProduct() const
{
    const auto rows = m_products->selectionModel()->selectedRows();
    if (rows.isEmpty()) return m_products->rowCount() == 1 ? m_products->item(0, 0)->text() : QString();
    return m_products->item(rows.first().row(), 0)->text();
}

void MainWindow::refreshConnection()
{
    const bool on = m_agent->connected();
    const QJsonObject st = m_agent->status();
    const bool paused = st.value("paused").toBool();
    const QString checkError = st.value("lastCheckError").toString();
    QString msg;
    if (!on) msg = tr("The update agent is not running. Start the Updraft service (updraftd) to manage software.");
    else if (!checkError.isEmpty()) msg = tr("Last check failed: %1").arg(checkError);
    if (on && msg.isEmpty() && !m_notice.isEmpty()) showBanner(m_notice, m_noticeTone);
    else showBanner(msg, int(on ? Tone::Warning : Tone::Danger));

    const bool haveSel = on && !selectedProduct().isEmpty();
    for (auto *b : {m_update, m_rollback, m_channel}) b->setEnabled(haveSel);
    m_check->setEnabled(on);
    m_pause->setEnabled(on);
    m_pause->setChecked(paused);
    m_pause->setText(paused ? tr("Resume updates") : tr("Pause updates"));
    m_pause->setIcon(ui_style::icon(paused ? Glyph::Play : Glyph::Pause));

    // header: connection chip and a one-line summary
    Tone chipTone = Tone::Success;
    QString chip = tr("Connected");
    if (!on) { chipTone = Tone::Danger; chip = tr("Agent offline"); }
    else if (paused) { chipTone = Tone::Warning; chip = tr("Updates paused"); }
    else if (!checkError.isEmpty()) { chipTone = Tone::Warning; chip = tr("Check failed"); }
    else if (st.value("state").toString() == u"working") { chipTone = Tone::Accent; chip = tr("Updating"); }
    else if (st.value("checking").toBool()) { chipTone = Tone::Accent; chip = tr("Checking"); }
    m_chip->setText(QStringLiteral("●  ") + chip);
    if (int(chipTone) != m_chipTone) { m_chipTone = int(chipTone); applyStyle(); }
    const QString lastCheck = st.contains("lastCheck") ? friendlyTime(st.value("lastCheck").toString(), false) : tr("never");
    m_subtitle->setText(on ? tr("%1 · last checked %2").arg(st.value("platform").toString(), lastCheck) : tr("Software updates for this computer"));

    // Agent tab
    m_info->setText(on ? tr("Facts the agent reports about this computer.") : tr("Not connected."));
    m_facts->setVisible(on);
    m_machine->setText(st.value("machineId").toString());
    m_platform->setText(st.value("platform").toString());
    m_serial->setText(st.contains("policySerial") ? QString::number(qint64(st.value("policySerial").toDouble())) : tr("none yet"));
    if (st.contains("policyExpires")) m_serial->setText(tr("%1, valid until %2").arg(m_serial->text(), friendlyTime(st.value("policyExpires").toString(), true)));
    m_lastCheck->setText(st.contains("lastCheck") ? friendlyTime(st.value("lastCheck").toString(), true) : tr("never"));
    m_updates->setText(paused ? tr("Paused") : st.contains("deferred") ? tr("Deferred: %1").arg(st.value("deferred").toString()) : tr("Active"));

    static_cast<EmptyState *>(m_empty)->setText(on ? tr("No managed software yet") : tr("Waiting for the update agent"),
                                                on ? tr("Products appear here once the agent has read its policy.")
                                                   : tr("Software and its updates show here when the agent is running."));
}

void MainWindow::refreshProducts()
{
    const QString keep = selectedProduct();
    const QJsonArray ps = m_agent->products();
    m_products->setRowCount(ps.size());
    m_empty->setVisible(ps.isEmpty());
    int sel = -1;
    for (int i = 0; i < ps.size(); ++i) {
        const QJsonObject o = ps[i].toObject();
        QString note = o.value("reason").toString();
        const QString act = o.value("action").toString();
        const QString target = o.value("target").toString();
        if (act == u"upgrade") note = tr("Update available");
        if (o.contains(u"pending")) {
            const QJsonObject p = o.value(u"pending").toObject();
            const QString reason = p.value(u"reason").toString();
            const QDateTime at = QDateTime::fromString(p.value(u"installAt").toString(), Qt::ISODate);
            if (reason == u"rollout" || reason == u"next") note = tr("Downloaded ahead of time");
            else if (reason == u"in-use") note = tr("Close %1").arg(openApplication(p));
            else if (at.isValid()) note = tr("Installs %1").arg(friendlyAt(at));
            else if (p.value(u"approved").toBool()) note = p.value(u"when").toString() == u"window" ? tr("Installs tonight") : tr("Installing");
            else note = tr("Ready to install");
        }
        else if (act == u"downgrade") note = tr("Recalled — will roll back");
        setRow(m_products, i, {o.value("name").toString(), o.value("installed").toString(QStringLiteral("—")).isEmpty() ? QStringLiteral("—") : o.value("installed").toString(),
                               target.isEmpty() ? QStringLiteral("—") : target, o.value("channel").toString(), o.value("state").toString(), QString(), note});
        if (QTableWidgetItem *name = m_products->item(i, 0)) {
            QFont f = name->font();
            f.setWeight(QFont::DemiBold);
            name->setFont(f);
            name->setIcon(ui_style::icon(Glyph::Package));
        }
        if (o.value("name").toString() == keep) sel = i;
    }
    if (sel >= 0) m_products->selectRow(sel);
    refreshRowBars();
    refreshConnection();
    refreshWhatsNew();
}

// The running job's product gets a bar in its row; other rows have none.
void MainWindow::refreshRowBars()
{
    const QJsonObject p = m_agent->progress();
    for (int r = 0; r < m_products->rowCount(); ++r) {
        const bool mine = !p.isEmpty() && m_products->item(r, 0) && m_products->item(r, 0)->text() == p.value("product").toString();
        if (!mine) { m_products->removeCellWidget(r, kProgressCol); continue; }
        QProgressBar *b = cellBar(m_products, r, kProgressCol);
        b->setValue(int(p.value("progress").toDouble() * 1000));
        b->setFormat(QStringLiteral("%1 %p%").arg(phaseName(p.value("phase").toString())));
        // some styles (macOS) draw no text on bars: say it in the State column too
        if (auto *st = m_products->item(r, kStateCol)) st->setText(QStringLiteral("%1 %2%").arg(phaseName(p.value("phase").toString())).arg(int(p.value("progress").toDouble() * 100)));
    }
}

void MainWindow::tick()
{
    // the percentages are spelled out here because some styles (macOS) draw no text on the bars
    const QJsonObject p = m_agent->progressNow();
    if (p.isEmpty()) { m_timeLabel->clear(); return; }
    const bool held = WorkPanel::held(WorkPanel::forJob(m_agent->work(), p.value("job").toInt(-1)));
    m_timeLabel->setText((held ? tr("Paused · ") : QString()) + tr("%1% done · %2: %3% · %4")
                             .arg(int(p.value("progress").toDouble() * 100))
                             .arg(phaseName(p.value("phase").toString()))
                             .arg(int(p.value("phaseProgress").toDouble() * 100))
                             .arg(QtAgentClient::progressTimeText(p)));
}

void MainWindow::refreshJobs()
{
    const QJsonArray jobs = m_agent->jobs();
    const QJsonObject live = m_agent->progress();
    m_jobs->setRowCount(jobs.size());
    for (int i = 0; i < jobs.size(); ++i) {
        const QJsonObject j = jobs[i].toObject();
        const QString state = j.value("state").toString();
        const bool held = state == u"paused" || WorkPanel::held(WorkPanel::forJob(m_agent->work(), j.value("job").toInt(-1)));
        const bool running = held || state == u"running";
        const QDateTime started = QDateTime::fromString(j.value("started").toString(), Qt::ISODateWithMs);
        const double secs = j.value("seconds").toDouble(-1);
        const QString result = state == u"succeeded" ? tr("Succeeded") : WorkPanel::stopped(j) ? tr("Stopped") : state == u"failed" ? tr("Failed") : state == u"rolledback" ? tr("Rolled back") : held ? tr("Paused") : running ? tr("Running") : state;
        setRow(m_jobs, i, {started.toLocalTime().toString(QStringLiteral("yyyy-MM-dd HH:mm:ss")), j.value("product").toString(), j.value("kind").toString(),
                           (j.value("from").toString().isEmpty() ? QString() : j.value("from").toString() + QStringLiteral(" → ")) + j.value("version").toString(),
                           result, secs >= 0 ? QString::fromStdString(base::ProgressText::duration(secs)) : (held ? tr("paused") : running ? tr("running") : QStringLiteral("—"))});
        if (!j.value("error").toString().isEmpty()) m_jobs->item(i, 4)->setToolTip(j.value("error").toString());
        QProgressBar *b = cellBar(m_jobs, i, 6);
        const bool isLive = running && live.value("job").toInt(-1) == j.value("job").toInt(-2);
        const double f = isLive ? live.value("progress").toDouble() : (state == u"succeeded" ? 1.0 : j.value("progress").toDouble());
        b->setValue(int(f * 1000));
        b->setFormat(state == u"succeeded" ? QStringLiteral("%p%") : running ? tr("%1 %p%").arg(phaseName(isLive ? live.value("phase").toString() : j.value("phase").toString()))
                                                                            : tr("stopped at %p%"));
    }
}

void MainWindow::refreshDetails()
{
    const bool hasText = !m_details->document()->isEmpty();
    m_detailsToggle->setVisible(hasText);
    m_detailsToggle->setText(m_detailsToggle->isChecked() ? tr("Hide details") : tr("Show details"));
    m_details->setVisible(hasText && m_detailsToggle->isChecked());
}

void MainWindow::refreshProgress()
{
    const QJsonObject p = m_agent->progress();
    const bool busy = !p.isEmpty();
    m_progressCard->setVisible(busy);
    refreshRowBars();
    refreshWorkButtons();
    if (busy && !m_tick.isActive()) m_tick.start();
    if (!busy) { m_tick.stop(); refreshDetails(); return; }
    m_bar->setValue(int(p.value("progress").toDouble() * 1000));
    const QString phase = p.value("phase").toString();
    m_phaseBar->setValue(int(p.value("phaseProgress").toDouble() * 1000));
    m_phaseBar->setFormat(QStringLiteral("%1 %p%").arg(phaseName(phase)));
    m_phaseBar->setToolTip(m_phaseBar->text());
    tick();
    // the Activity tab's row for this job follows along
    for (int r = 0; r < m_jobs->rowCount(); ++r)
        if (r < m_agent->jobs().size() && m_agent->jobs()[r].toObject().value("job").toInt() == p.value("job").toInt())
            if (auto *b = qobject_cast<QProgressBar *>(m_jobs->cellWidget(r, 6))) { b->setValue(int(p.value("progress").toDouble() * 1000)); b->setFormat(QStringLiteral("%1 %p%").arg(phaseName(phase))); }
    QString text = tr("%1 %2 %3 — %4").arg(p.value("kind").toString(), p.value("product").toString(), p.value("version").toString(), p.value("detail").toString());
    if (phase == u"download" && p.contains("total"))
        text += tr("  (%1 of %2 · %3/s · ETA %4)").arg(QtText::bytesIec(p.value("bytes").toDouble()), QtText::bytesIec(p.value("total").toDouble()),
                                                        QtText::bytesIec(p.value("rate").toDouble()), QtAgentClient::humanEta(p.value("eta").toDouble(-1)));
    else if (phase == u"install" && p.contains("opCount"))
        text += tr("  (step %1 of %2%3)").arg(p.value("opIndex").toInt() + 1).arg(p.value("opCount").toInt())
                    .arg(p.value("item").toString().isEmpty() ? QString() : QStringLiteral(" · ") + p.value("item").toString());
    m_progressLabel->setText(text);
    if (!p.value("detail").toString().isEmpty() && phase == u"install") m_details->appendPlainText(p.value("detail").toString());
    refreshDetails();
}

// Pause and Resume on the progress card follow what the agent says it would do with the running install.
void MainWindow::refreshWorkButtons()
{
    const QJsonObject w = WorkPanel::forJob(m_agent->work(), m_agent->progress().value("job").toInt(-1));
    const bool paused = w.value("state").toString() == u"paused" || w.value("state").toString() == u"pausing";
    m_pauseWork->setVisible(!paused);
    m_resumeWork->setVisible(paused);
    m_pauseWork->setEnabled(WorkPanel::allows(w, QStringLiteral("pause")));
    m_resumeWork->setEnabled(WorkPanel::allows(w, QStringLiteral("resume")));
    m_cancel->setEnabled(WorkPanel::allows(w, QStringLiteral("stop")));   // not in a health check or a vendor installer
    tick();
}

void MainWindow::refreshHistory()
{
    const QJsonArray h = m_agent->history();
    m_history->setRowCount(h.size());
    for (int i = 0; i < h.size(); ++i) {
        const QJsonObject o = h[i].toObject();
        setRow(m_history, i, {friendlyTime(o.value("ts").toString(), true), o.value("level").toString(), o.value("product").toString(), o.value("message").toString()});
        if (auto *t = m_history->item(i, 0)) t->setToolTip(o.value("ts").toString());
    }
}

// The selected product's waiting release, else the first product that has one.
QJsonObject MainWindow::pendingRelease(QString *product) const
{
    const QString sel = selectedProduct();
    QJsonObject first;
    QString firstName;
    for (const QJsonValue &v : m_agent->products()) {
        const QJsonObject o = v.toObject();
        if (!o.contains(u"pending")) continue;
        // a package fetched ahead of time is not an update for this machine yet: nothing to show or ask
        if (const QString r = o.value(u"pending").toObject().value(u"reason").toString(); r == u"rollout" || r == u"next") continue;
        if (o.value(u"name").toString() == sel) { *product = sel; return o.value(u"pending").toObject(); }
        if (firstName.isEmpty()) { firstName = o.value(u"name").toString(); first = o.value(u"pending").toObject(); }
    }
    *product = firstName;
    return first;
}

// "Sat 02:00" within the coming week, a short date and time beyond it
QString MainWindow::friendlyAt(const QDateTime &at)
{
    const QDateTime now = QDateTime::currentDateTime();
    if (at.date() == now.date()) return tr("today %1").arg(QLocale().toString(at.time(), QLocale::ShortFormat));
    if (now.daysTo(at) >= 0 && now.daysTo(at) < 7) return QLocale().toString(at, QStringLiteral("ddd HH:mm"));
    return QLocale().toString(at, QLocale::ShortFormat);
}

void MainWindow::refreshWhatsNew()
{
    QString product;
    const QJsonObject p = pendingRelease(&product);
    m_whatsNew->setVisible(!product.isEmpty() && m_agent->connected());
    if (product.isEmpty()) return;
    const QString version = p.value(u"version").toString();
    const bool approved = p.value(u"approved").toBool();
    const QString when = p.value(u"when").toString();
    const bool tonight = approved && when == u"window";
    const QDateTime at = QDateTime::fromString(p.value(u"installAt").toString(), Qt::ISODate);
    const bool timed = at.isValid();   // the agent clears it when the time has come
    // approved for a time, or released by a schedule: can still be sped up or moved
    const bool movable = approved && when != u"now";
    m_whatsNewTitle->setText(tonight ? tr("%1 %2 will be installed tonight").arg(product, version)
                             : timed ? tr("%1 %2 is ready: installs %3").arg(product, version, friendlyAt(at))
                                     : tr("%1 %2 is ready to install").arg(product, version));
    QStringList info;
    const QString from = p.value(u"from").toString();
    info << (from.isEmpty() ? tr("Downloaded and verified.") : tr("Downloaded and verified; replaces %1.").arg(from));
    const QDateTime forceAt = QDateTime::fromString(p.value(u"forceAt").toString(), Qt::ISODate);
    if (forceAt.isValid()) info << tr("The publisher requires this update: it installs on its own after %1.").arg(QLocale().toString(forceAt, QLocale::ShortFormat));
    m_whatsNewInfo->setText(info.join(u' '));
    const QString notes = p.value(u"notes").toString().trimmed();
    // Markdown as rich text; the view never fetches anything (no remote images), links go through openLink
    if (notes.isEmpty()) m_notes->setPlainText(tr("The publisher gave no release notes."));
    else {
        // images are never loaded (no tracking pixels, nothing fetched): show their alt text instead
        static const QRegularExpression image(QStringLiteral(R"(!\[([^\]]*)\]\([^)]*\))"));
        QString md = notes;
        md.replace(image, QStringLiteral("\\1"));
        m_notes->setMarkdown(md);
    }
    const bool window = m_agent->status().value(u"maintenanceWindow").toBool();
    const bool asks = p.value(u"reason").toString() == u"approval";
    const bool attended = p.value(u"reason").toString() == u"attended";
    if (attended) {   // a vendor installer with its own window: verified, then started by the user
        m_whatsNewTitle->setText(tr("%1 %2 needs you to run its installer").arg(product, version));
        m_whatsNewInfo->setText(p.contains(u"launchedAt") ? tr("The installer was started. Updraft cannot see how it ends.")
                                                           : tr("Downloaded and verified. The vendor's installer runs only when you start it."));
    }
    const bool inUse = p.value(u"reason").toString() == u"in-use";
    if (inUse) {
        m_whatsNewTitle->setText(tr("%1 %2 is ready to install").arg(product, version));
        m_whatsNewInfo->setText(tr("Installs when %1 is closed.").arg(openApplication(p)));
    }
    m_installNow->setText(attended ? tr("Run installer") : tr("Install now"));
    m_installNow->setEnabled(attended || inUse || !approved || movable);
    m_installAt->setVisible(!attended && !inUse);
    m_tonight->setVisible(window && asks && !attended);
    m_tonight->setEnabled(!approved);
    m_installAt->setEnabled(!approved || movable);
    m_skip->setEnabled(inUse || !approved || movable);
}

QString MainWindow::openApplication(const QJsonObject &pending) { return QFileInfo(pending.value(u"app").toString()).completeBaseName(); }

void MainWindow::onUpdate()
{
    const QString p = selectedProduct();
    for (const QJsonValue &v : m_agent->products()) {
        const QJsonObject o = v.toObject();
        if (o.value("name").toString() == p && !o.value("target").toString().isEmpty()) { m_agent->install(p, o.value("target").toString()); return; }
    }
    m_agent->checkNow();   // nothing resolved yet: ask the agent to look again
}

void MainWindow::onRollback()
{
    const QString p = selectedProduct();
    QString previous, installed;
    for (const QJsonValue &v : m_agent->products()) {
        const QJsonObject o = v.toObject();
        if (o.value("name").toString() == p) { previous = o.value("previous").toString(); installed = o.value("installed").toString(); }
    }
    const QString v = pickVersion(tr("Roll back %1").arg(p), tr("Version to install (installed: %1):").arg(installed.isEmpty() ? tr("none") : installed), previous.isEmpty() ? QStringList() : QStringList{previous}, previous);
    if (!v.isEmpty()) m_agent->rollback(p, v);
}

void MainWindow::onChannel()
{
    const QString p = selectedProduct();
    QStringList channels{"stable", "beta"};
    QString now;
    for (const QJsonValue &v : m_agent->products()) if (v[u"name"].toString() == p) now = v[u"channel"].toString();
    if (!now.isEmpty() && !channels.contains(now)) channels.prepend(now);
    bool ok = false;
    const QString ch = QInputDialog::getItem(this, tr("Change channel"), tr("Channel for %1:").arg(p), channels, int(std::max<qsizetype>(0, channels.indexOf(now))), true, &ok);
    if (ok && !ch.trimmed().isEmpty()) m_agent->setChannel(p, ch.trimmed());
}

} // namespace updraft::ui
