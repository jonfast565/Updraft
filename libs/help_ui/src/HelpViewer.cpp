#include "updraft/help_ui/HelpViewer.h"

#include "updraft/help/HelpPages.h"
#include "updraft/help_ui/HelpFiles.h"
#include "updraft/quick_style/HelpDoor.h"

namespace updraft::help_ui
{

HelpViewer::HelpViewer(QSettings* settings, System system)
    : m_settings(settings),
      m_system(std::move(system))
{
    quick_style::HelpDoor::opener() = [this](const QString& where)
    {
        show(where);
    };
}

HelpViewer::~HelpViewer()
{
    quick_style::HelpDoor::opener() = nullptr;
}

void HelpViewer::show(const QString& where)
{
    const help::HelpBook& book = HelpFiles::book();
    const QString topic =
        book.find(where.toStdString()) ? where : QString::fromStdString(help::HelpPages::topicOf(where.toStdString()));

    if (m_system(topic))
    {
        return;
    }

    if (!m_window)
    {
        m_window = std::make_unique<HelpWindow>(book, m_settings);
    }

    m_window->show(topic);
}

} // namespace updraft::help_ui
