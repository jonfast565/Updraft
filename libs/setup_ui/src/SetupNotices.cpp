#include "updraft/setup_ui/SetupNotices.h"

#include "updraft/quick_style/Engine.h"

#include <QCoreApplication>
#include <QEventLoop>

namespace updraft::setup_ui
{

using quick_style::Engine;

Preparing::Preparing(int patienceMs, QObject* parent)
    : QObject(parent),
      m_patience(patienceMs)
{
    m_since.start();
}

void Preparing::update(double fraction, const QString& stage)
{
    m_value = fraction;
    m_words = QObject::tr("Preparing setup: %1…").arg(stage.toLower());
    emit changed();

    if (!m_window && m_since.elapsed() >= m_patience && fraction < 1)
    {
        m_window = Engine::shared().window("Updraft.Setup", "PreparingView",
                                           { { QStringLiteral("preparing"), QVariant::fromValue(this) } });
        m_window->show();
    }

    if (m_window)
    {
        QCoreApplication::processEvents(QEventLoop::ExcludeUserInputEvents);
    }
}

Refusal::Refusal(const QString& why, QObject* parent)
    : QObject(parent),
      m_why(why),
      m_window(Engine::shared().window("Updraft.Setup", "RefusalView",
                                       { { QStringLiteral("refusal"), QVariant::fromValue(this) } }))
{}

void Refusal::exec()
{
    QEventLoop loop;
    connect(m_window.get(), &QWindow::visibleChanged, &loop,
            [&loop](bool on)
            {
                if (!on)
                {
                    loop.quit();
                }
            });
    m_window->show();
    m_window->raise();
    m_window->requestActivate();
    loop.exec();
}

} // namespace updraft::setup_ui
