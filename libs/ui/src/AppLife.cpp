#include "updraft/ui/AppLife.h"

#include <QGuiApplication>
#include <QWindow>

#include <algorithm>

namespace updraft::ui
{

AppLife::AppLife(Facts facts, int everyMs, QObject* parent)
    : QObject(parent),
      m_facts(std::move(facts))
{
    m_again.setInterval(everyMs);
    connect(&m_again, &QTimer::timeout, this, &AppLife::check);
}

bool AppLife::windowOpen()
{
    const auto all = QGuiApplication::topLevelWindows();

    const auto matches = [](const QWindow* w)
    {
        return w->isVisible() && (w->type() == Qt::Window || w->type() == Qt::Dialog);
    };

    return std::ranges::any_of(all, matches);
}

void AppLife::check()
{
    if (windowOpen() || m_facts.reachable() || m_facts.needed())
    {
        return m_again.start();
    }

    m_again.stop();
    emit quit();
}

} // namespace updraft::ui
