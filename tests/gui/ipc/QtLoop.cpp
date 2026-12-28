#include "QtLoop.h"

#include <doctest/doctest.h>
#include <cmath>
#include <cstring>
#include <QtCore>
#include <QCoreApplication>
#include <QElapsedTimer>
#include <QEventLoop>

namespace updraft::test::ipc_cases
{

void QtLoop::runUntil(const std::function<bool()>& done, int ms)
{
    QElapsedTimer timer;

    timer.start();

    while (!done() && timer.elapsed() < ms)
    {
        QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
    }
}

} // namespace updraft::test::ipc_cases
