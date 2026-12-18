#include "updraft/fleet_ui/ActivityPage.h"
#include "updraft/fleet_ui/EmptyState.h"

namespace updraft::fleet_ui {

ActivityPage::ActivityPage(QWidget *parent) : QWidget(parent), m_list(new QListWidget), m_stack(new QStackedLayout)
{
    m_list->setAccessibleName(QStringLiteral("Activity in this session"));
    m_list->setSelectionMode(QAbstractItemView::NoSelection);
    m_list->setFrameShape(QFrame::NoFrame);
    m_stack->addWidget(new EmptyState(ui_style::Glyph::Activity, QStringLiteral("Nothing yet"),
                                      QStringLiteral("Connections, pushes and rule changes made here are listed as they happen.")));
    m_stack->addWidget(m_list);
    setLayout(m_stack);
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
