#include "updraft/ui_style/Parts.h"

#include "updraft/ui_style/Metrics.h"

#include <QHeaderView>
#include <QLabel>
#include <QPushButton>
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

QPushButton *Buttons::primary(QPushButton *b)
{
    b->setObjectName(QStringLiteral("primary"));
    b->setDefault(true);
    return b;
}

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
