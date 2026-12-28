// What the setup wizard decides and says, without a window: folders, pages, stopping, the script's questions, the
// progress. The last cases look at the windows for what only they can show.
#include "../support/QtCustomPageSupport.h"
#include "../support/SetupLook.h"
#include "QtPump.h"
#include "support/Main.h"
#include "updraft/setup_ui/FolderCheck.h"
#include "updraft/setup_ui/Translations.h"

#include <QApplication>

using namespace updraft;

int main(int argc, char** argv)
{
    if (qEnvironmentVariableIsEmpty("QT_QPA_PLATFORM"))
    {
        qputenv("QT_QPA_PLATFORM", "offscreen");
    }

    QApplication app(argc, argv);

    ::updraft::test::QtPump::install();
    return ::updraft::test::Main::run(argc, argv);
}
