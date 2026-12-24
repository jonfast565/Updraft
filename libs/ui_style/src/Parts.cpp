#include "updraft/ui_style/Parts.h"

#include "updraft/ui_style/Metrics.h"

#include <QEvent>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QPushButton>
#include <QStackedWidget>
#include <QTabBar>
#include <QTableView>
#include <QVBoxLayout>

namespace updraft::ui_style {

int Metrics::rowHeight(const QWidget *w) { return w->fontMetrics().height() + 14; }

QLabel *Labels::title(const QString &text)
{
    QLabel *l = section(text);
    l->setObjectName(QStringLiteral("title"));
    return l;
}

QLabel *Labels::section(const QString &text)
{
    auto *l = new QLabel(text);
    l->setTextFormat(Qt::PlainText);
    l->setObjectName(QStringLiteral("sectionTitle"));
    return l;
}

QLabel *Labels::muted(const QString &text)
{
    auto *l = new QLabel(text);
    l->setTextFormat(Qt::PlainText);
    l->setWordWrap(true);
    l->setProperty("muted", true);
    return l;
}

Card::Card(const QString &title, QWidget *parent) : QFrame(parent), m_body(new QVBoxLayout(this))
{
    setObjectName(QStringLiteral("card"));
    m_body->setContentsMargins(Metrics::Large, Metrics::Medium, Metrics::Large, Metrics::Medium);
    m_body->setSpacing(Metrics::Small);
    if (!title.isEmpty()) m_body->addWidget(Labels::section(title));
}

Badge::Badge(QWidget *parent) : QFrame(parent), m_label(new QLabel)
{
    setObjectName(QStringLiteral("badge"));
    m_label->setTextFormat(Qt::PlainText);
    auto *l = new QHBoxLayout(this);
    l->setContentsMargins(10, 3, 11, 3);
    l->addWidget(m_label);
}

void Badge::say(const QString &text, Tone tone)
{
    m_text = text;
    m_label->setText(QStringLiteral("●  ") + text);
    m_label->setAccessibleName(text);
    if (tone == m_tone) return;
    m_tone = tone;
    restyle();
}

void Badge::restyle()
{
    const QPalette pal = window()->palette();
    const QColor c = toneColor(m_tone, pal);
    const auto faint = [&c](double a) { QColor f = c; f.setAlphaF(float(a)); return css(f); };
    const QString sheet = QStringLiteral("QFrame#badge { background: %2; border: 1px solid %3; border-radius: 9px; }"   // under half the height: Qt draws larger radii square
                                         "QFrame#badge QLabel { color: %1; background: transparent; font-weight: 600; }")
                              .arg(css(c), faint(isDark(pal) ? 0.18 : 0.12), faint(0.24));
    if (sheet != styleSheet()) setStyleSheet(sheet);
}

void Badge::changeEvent(QEvent *e)
{
    QFrame::changeEvent(e);
    if (e->type() != QEvent::PaletteChange || m_queued) return;
    m_queued = true;
    QMetaObject::invokeMethod(this, [this] { m_queued = false; restyle(); }, Qt::QueuedConnection);   // once the window has the new palette
}

QPushButton *Buttons::primary(QPushButton *b)
{
    b->setObjectName(QStringLiteral("primary"));
    b->setDefault(true);
    return b;
}

Views::Views(const QString &name, QWidget *parent) : QWidget(parent), m_bar(new QTabBar), m_views(new QStackedWidget)
{
    m_bar->setAccessibleName(name);
    m_bar->setDrawBase(false);
    m_bar->setExpanding(false);
    auto *l = new QVBoxLayout(this);
    l->setContentsMargins(0, 0, 0, 0);
    l->setSpacing(Metrics::Medium);
    l->addWidget(m_bar, 0, Qt::AlignLeft);
    l->addWidget(m_views, 1);
    connect(m_bar, &QTabBar::currentChanged, m_views, &QStackedWidget::setCurrentIndex);
    connect(m_bar, &QTabBar::currentChanged, this, &Views::changed);
}

int Views::add(QWidget *view, const QString &title)
{
    m_views->addWidget(view);   // first: the first tab becomes the current one at once
    return m_bar->addTab(title);
}

void Views::setTitle(int i, const QString &title) { m_bar->setTabText(i, title); }
QString Views::title(int i) const { return m_bar->tabText(i); }
int Views::count() const { return m_bar->count(); }
int Views::current() const { return m_bar->currentIndex(); }
void Views::show(int i) { m_bar->setCurrentIndex(i); }

void Tables::prepare(QTableView *t, const QString &name)
{
    t->setAccessibleName(name);
    t->setEditTriggers(QAbstractItemView::NoEditTriggers);
    t->setSelectionBehavior(QAbstractItemView::SelectRows);
    t->setShowGrid(false);
    t->setTabKeyNavigation(false);   // Tab leaves the table, the arrows move in it
    t->verticalHeader()->hide();
    t->verticalHeader()->setDefaultSectionSize(Metrics::rowHeight(t));
    t->horizontalHeader()->setDefaultAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    t->horizontalHeader()->setHighlightSections(false);
}

} // namespace updraft::ui_style
