#include "updraft/ui/AppLife.h"

#include <QApplication>

#include <algorithm>

namespace updraft::ui {

AppLife::AppLife(Facts facts, int everyMs, QObject *parent) : QObject(parent), m_facts(std::move(facts))
{
    m_again.setInterval(everyMs);
    connect(&m_again, &QTimer::timeout, this, &AppLife::check);
}

bool AppLife::windowOpen()
{
    const auto all = QApplication::topLevelWidgets();
    return std::any_of(all.begin(), all.end(), [](const QWidget *w) { return w->isVisible() && (w->windowType() == Qt::Window || w->windowType() == Qt::Dialog); });
}

void AppLife::check()
{
    if (windowOpen() || m_facts.reachable() || m_facts.needed()) return m_again.start();
    m_again.stop();
    emit quit();
}

} // namespace updraft::ui
