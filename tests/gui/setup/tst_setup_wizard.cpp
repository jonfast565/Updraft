#include "../support/QtCustomPageSupport.h"
#include "../support/QtSetupFixture.h"
#include "../support/SetupLook.h"
#include "QtPump.h"
#include "support/TestUtil.h"
#include "updraft/base/Text.h"
#include "updraft/setup_ui/SetupWindow.h"
#include "updraft/setup_ui/Translations.h"
#include "updraft/uds/Files.h"

#include <QApplication>
#include <QCoreApplication>
#include <QDirIterator>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPainter>
#include <QProcess>
#include <QRegularExpression>
#include <QTemporaryDir>
#include <QTest>

using namespace updraft;

int main(int argc, char** argv)
{
    if (qEnvironmentVariableIsEmpty("QT_QPA_PLATFORM"))
    {
        qputenv("QT_QPA_PLATFORM", "offscreen"); // screenshots: set it to cocoa
    }

    QApplication app(argc, argv);

    ::updraft::test::QtPump::install();
    return ::updraft::test::Main::run(argc, argv);
}
