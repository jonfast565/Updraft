#include "updraft/setup_ui/Refusal.h"

#include "updraft/quick_style/Engine.h"

#include <QCoreApplication>
#include <QEventLoop>
#include <QVariant>
#include <QWindow>

namespace updraft::setup_ui
{

using quick_style::Engine;

Refusal::Refusal(const QString& why, QObject* parent)
    : QObject(parent),
      m_why(why),
      m_window(Engine::shared().window("Updraft.Setup", "RefusalView",
                                       { { QStringLiteral("refusal"), QVariant::fromValue(this) } }))
{}

void Refusal::exec()
{
    QEventLoop loop;

    const auto onVisibleChanged = [&loop](bool on)
    {
        if (!on)
        {
            loop.quit();
        }
    };

    connect(m_window.get(), &QWindow::visibleChanged, &loop, onVisibleChanged);
    m_window->show();
    m_window->raise();
    m_window->requestActivate();
    loop.exec();
}

} // namespace updraft::setup_ui
