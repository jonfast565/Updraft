#include "updraft/ui/RestartNotice.h"

#include "updraft/ui/MainWindow.h"
#include "updraft/ui_style/Icons.h"
#include "updraft/ui_style/InfoBubble.h"
#include "updraft/ui_style/Metrics.h"
#include "updraft/ui_style/Theme.h"

#include <QDialogButtonBox>
#include <QEvent>
#include <QHBoxLayout>
#include <QVBoxLayout>

#include <algorithm>

namespace updraft::ui {

using Phase = client::RestartPlan::Phase;

QDateTime RestartNotice::local(base::TimePoint t)
{
    return QDateTime::fromSecsSinceEpoch(std::chrono::duration_cast<std::chrono::seconds>(t.time_since_epoch()).count());
}

RestartNotice::RestartNotice(const client::RestartPlan &plan, QWidget *parent)
    : QDialog(parent, Qt::Dialog | Qt::WindowStaysOnTopHint), m_headline(new QLabel), m_details(new QLabel), m_countdown(new QLabel),
      m_hour(new QPushButton(tr("Postpone 1 hour"))), m_latest(new QPushButton), m_box(new QDialogButtonBox(QDialogButtonBox::Close)), m_close(m_box->button(QDialogButtonBox::Close))
{
    setAttribute(Qt::WA_ShowWithoutActivating);
    setWindowTitle(tr("Restart"));
    setStyleSheet(ui_style::styleSheet(palette()));
    for (QLabel *l : {m_headline, m_details}) {
        l->setTextFormat(Qt::PlainText);   // the name comes from outside
        l->setWordWrap(true);
    }
    QFont f = m_headline->font();
    f.setBold(true);
    f.setPointSizeF(f.pointSizeF() * 1.2);
    m_headline->setFont(f);
    m_countdown->setProperty("muted", true);

    auto *mark = new QLabel;
    mark->setPixmap(ui_style::glyphPixmap(ui_style::Glyph::Power, 36, ui_style::toneColor(ui_style::Tone::Warning, palette()), devicePixelRatioF()));
    auto *text = new QVBoxLayout;
    text->addWidget(m_headline);
    text->addLayout(ui_style::InfoBubble::beside(m_details, tr("Restart"),
        tr("Whoever runs this computer decides when it may restart and how long you can put it off. Restarting it yourself before then also counts."), true));
    auto *top = new QHBoxLayout;
    top->setSpacing(ui_style::Metrics::Large);
    top->addWidget(mark, 0, Qt::AlignTop);
    top->addLayout(text, 1);
    auto *buttons = new QHBoxLayout;
    buttons->addWidget(m_countdown, 1);
    for (QPushButton *b : {m_hour, m_latest}) m_box->addButton(b, QDialogButtonBox::ActionRole);
    buttons->addWidget(m_box);
    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(ui_style::Metrics::Page, ui_style::Metrics::Page, ui_style::Metrics::Page, ui_style::Metrics::Large);
    root->setSpacing(ui_style::Metrics::Large);
    root->addLayout(top);
    root->addLayout(buttons);

    m_hour->setAccessibleName(tr("Postpone the restart by one hour"));
    m_close->setAccessibleName(tr("Close this notice"));
    m_hour->setAutoDefault(false);
    m_latest->setAutoDefault(false);
    m_close->setDefault(true);
    connect(m_close, &QPushButton::clicked, this, &QDialog::accept);
    connect(m_hour, &QPushButton::clicked, this, [this] { emit postponeRequested(60); });
    connect(m_latest, &QPushButton::clicked, this, [this] {
        // rounded up: the agent holds it to the owner's limit
        const qint64 s = QDateTime::currentDateTime().secsTo(local(m_plan.latest));
        emit postponeRequested(int(std::clamp<qint64>(s / 60 + 1, 1, 7 * 24 * 60)));
    });
    connect(&m_timer, &QTimer::timeout, this, &RestartNotice::count);
    m_timer.start(1000);
    setPlan(plan);
}

void RestartNotice::setPlan(const client::RestartPlan &plan)
{
    m_plan = plan;
    const bool going = plan.phase == Phase::Restarting;
    m_headline->setText(going ? tr("This computer is restarting.") : tr("This computer restarts %1.").arg(MainWindow::friendlyAt(local(plan.at))));
    QStringList lines{going ? QString() : tr("Save your work.")};
    if (!plan.by.empty()) lines << tr("Asked by %1.").arg(QString::fromStdString(plan.by));
    if (!going && !plan.postpone) lines << tr("It can't be put off any longer.");
    lines.removeAll(QString());
    m_details->setText(lines.join(u' '));
    const QString latest = MainWindow::friendlyAt(local(plan.latest));
    m_latest->setText(tr("Postpone to %1").arg(latest));
    m_latest->setAccessibleName(tr("Postpone the restart to %1, the latest possible").arg(latest));
    m_latest->setVisible(plan.postpone);
    // an hour from now must be later than the plan and earlier than the limit
    const QDateTime hour = QDateTime::currentDateTime().addSecs(3600);
    m_hour->setVisible(plan.postpone && hour > local(plan.at) && hour < local(plan.latest));
    count();
    fitText();
}

void RestartNotice::setProblem(const QString &text)
{
    m_details->setText(text);
    fitText();
}

// Wrapped text needs its height told: a dialog sizes itself for a label's own idea of its width, and would cut the rest.
void RestartNotice::fitText()
{
    int width = m_countdown->fontMetrics().horizontalAdvance(tr("less than a minute left")) + 60;   // the countdown and the margins
    for (QPushButton *b : {m_hour, m_latest, m_close}) {
        b->ensurePolished();
        b->setMinimumWidth(b->sizeHint().width());   // its whole text: a time can be long
        if (b->isVisibleTo(this)) width += b->minimumWidth() + 12;
    }
    width = std::max(width, 520);
    setFixedWidth(width);
    layout()->activate();
    setMinimumHeight(layout()->totalHeightForWidth(width));
    adjustSize();
}

void RestartNotice::changeEvent(QEvent *e)
{
    QDialog::changeEvent(e);
    if (e->type() == QEvent::PaletteChange) setStyleSheet(ui_style::styleSheet(palette()));
    if (e->type() == QEvent::FontChange && layout()) fitText();
}

void RestartNotice::count()
{
    const qint64 s = QDateTime::currentDateTime().secsTo(local(m_plan.at));
    const bool shown = m_plan.phase == Phase::Warning && s > 0;
    m_countdown->setText(!shown ? QString() : s < 60 ? tr("less than a minute left") : s < 120 ? tr("1 minute left") : tr("%1 minutes left").arg(s / 60));
}

} // namespace updraft::ui
