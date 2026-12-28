#include "CurlOnQtBackend.h"

#include "support/ElapsedTimer.h"
#include "updraft/io/Timer.h"

#include <doctest/doctest.h>

#include <QCoreApplication>
#include <QEventLoop>

#include <cmath>
#include <cstring>

namespace updraft::test::httpcases
{

void CurlOnQtBackend::runUntil(const std::function<bool()>& done, int ms)
{
    ::updraft::test::ElapsedTimer t;

    t.start();

    while (!done() && t.elapsed() < ms)
    {
        QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
    }
}

} // namespace updraft::test::httpcases
