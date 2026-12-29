#include "updraft/help_ui/HelpWindow.h"

#include "updraft/quick_style/Engine.h"
#include "updraft/quick_style/WindowPlace.h"

#include <QGuiApplication>
#include <QSettings>

namespace updraft::help_ui
{

HelpWindow::HelpWindow(const help::HelpBook& book, QSettings* settings, QObject* parent)
    : QObject(parent),
      m_desk(book),
      m_window(quick_style::Engine::shared().window("Updraft.Help", "HelpMain",
                                                    { { QStringLiteral("desk"), QVariant::fromValue(&m_desk) } }))
{
    m_window->setIcon(QGuiApplication::windowIcon()); // of the program it belongs to
    quick_style::WindowPlace::keep(settings, "windows/help", *m_window);
}

void HelpWindow::show(const QString& topic)
{
    m_desk.setSearch({});
    m_desk.open(topic);
    quick_style::WindowPlace::bring(*m_window);
}

} // namespace updraft::help_ui
