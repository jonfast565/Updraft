#include "updraft/packager_ui/PackagerWindow.h"

#include "updraft/quick_style/Engine.h"
#include "updraft/quick_style/WindowPlace.h"
#include "updraft/ui_style/Icons.h"

#include <QCoreApplication>
#include <QFileOpenEvent>

namespace updraft::packager_ui
{

PackagerWindow::PackagerWindow(QSettings* settings, QObject* parent)
    : QObject(parent),
      m_window(quick_style::Engine::shared().window("Updraft.Packager", "PackagerMain",
                                                    { { QStringLiteral("desk"), QVariant::fromValue(&m_desk) } }))
{
    m_window->setIcon(ui_style::packagerIcon());
    quick_style::WindowPlace::keep(settings, "windows/packager", *m_window);

    if (settings)
    {
        m_desk.setSettings(settings);
    }

    connect(m_window.get(), SIGNAL(quitAsked()), this, SIGNAL(quitRequested())); // declared in the QML
    qApp->installEventFilter(this);
}

void PackagerWindow::show()
{
    quick_style::WindowPlace::bring(*m_window);
}

bool PackagerWindow::eventFilter(QObject* watched, QEvent* e)
{
    if (e->type() != QEvent::FileOpen)
    {
        return QObject::eventFilter(watched, e);
    }

    m_desk.open(static_cast<QFileOpenEvent*>(e)->file());
    return true;
}

} // namespace updraft::packager_ui
