// The main for doctest suites on a Qt event loop: a QApplication for the GUI suites (UPDRAFT_TEST_WIDGETS), else a
// QCoreApplication, with waits that run its events.
#include "QtPump.h"
#include "support/Main.h"

#ifdef UPDRAFT_TEST_WIDGETS
#include <QApplication>
using App = QApplication;
#else
using App = QCoreApplication;
#endif

int main(int argc, char** argv)
{
    App app(argc, argv);

    updraft::test::QtPump::install();
    return updraft::test::Main::run(argc, argv);
}
