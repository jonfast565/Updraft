#include "updraft/fleet_ui/ActivityPage.h"
#include "updraft/fleet_ui/EmptyState.h"

#include <QTabBar>
#include <QVBoxLayout>

namespace updraft::fleet_ui {

ActivityPage::ActivityPage(QWidget *parent) : QWidget(parent), m_list(new QListWidget), m_stack(new QStackedLayout), m_tabs(new QTabWidget), m_record(new ServerRecordView)
{
    m_list->setAccessibleName(QStringLiteral("Activity in this session"));
    m_list->setSelectionMode(QAbstractItemView::NoSelection);
    m_list->setFrameShape(QFrame::NoFrame);
    m_stack->addWidget(new EmptyState(ui_style::Glyph::Activity, QStringLiteral("Nothing yet"),
                                      QStringLiteral("Connections, pushes and rule changes made here are listed as they happen.")));
    m_stack->addWidget(m_list);
    auto *session = new QWidget;
    session->setLayout(m_stack);
    m_tabs->addTab(session, QStringLiteral("This session"));
    m_tabs->addTab(m_record, QStringLiteral("Server record"));
    m_tabs->setAccessibleName(QStringLiteral("Activity views"));
    m_tabs->tabBar()->setAccessibleName(QStringLiteral("Activity views"));
    auto *l = new QVBoxLayout(this);
    l->setContentsMargins(0, 0, 0, 0);
    l->addWidget(m_tabs);
    connect(m_tabs, &QTabWidget::currentChanged, this, [this] { emit recordShown(isVisible() && m_tabs->currentWidget() == m_record); });
}

void ActivityPage::showEvent(QShowEvent *e)
{
    QWidget::showEvent(e);
    emit recordShown(m_tabs->currentWidget() == m_record);
}

void ActivityPage::hideEvent(QHideEvent *e)
{
    QWidget::hideEvent(e);
    emit recordShown(false);
}

void ActivityPage::add(const QString &text, ui_style::Tone tone, const QDateTime &when)
{
    // The tone is written out as well as coloured, so it never rides on colour alone.
    const QString mark = tone == ui_style::Tone::Danger ? QStringLiteral("Problem · ") : tone == ui_style::Tone::Success ? QStringLiteral("Done · ") : QString();
    auto *it = new QListWidgetItem(QStringLiteral("%1   %2%3").arg(when.toString(QStringLiteral("HH:mm:ss")), mark, text));
    if (tone == ui_style::Tone::Danger) it->setForeground(ui_style::toneColor(tone, palette()));
    m_list->insertItem(0, it);
    while (m_list->count() > kMaxEntries) {
        const std::unique_ptr<QListWidgetItem> dropped(m_list->takeItem(m_list->count() - 1));   // takeItem hands it over
    }
    m_stack->setCurrentIndex(1);
}

} // namespace updraft::fleet_ui
