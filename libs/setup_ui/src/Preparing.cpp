#include "updraft/setup_ui/Preparing.h"

#include "updraft/quick_style/Engine.h"

#include <QCoreApplication>
#include <QEventLoop>
#include <QVariant>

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

} // namespace updraft::setup_ui
