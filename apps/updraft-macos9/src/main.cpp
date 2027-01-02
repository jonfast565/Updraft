// Updraft for System 6 to Mac OS 9: the window and the engine in one application, because there is no command line.
// Settings, records and private copies are in the application's folder. It checks when it opens, every hour
// while it is open and as soon as the fleet has something for it; what the settings call automatic is installed then.
#include "Application.h"
#include "Controls.h"
#include "Mac9Host.h"
#include "MacFile.h"
#include "MacInput.h"
#include "MainWindow.h"
#include "NoRandom.h"
#include "SettingsWindow.h"

#include <cxxabi.h>
#include <AppleEvents.h>
#include <Devices.h>
#include <Dialogs.h>
#include <Fonts.h>
#include <LowMem.h>
#include <Menus.h>
#include <Processes.h>
#include <SegLoad.h>
#include <TextEdit.h>

using namespace updraft;

int main()
{
    Application::start();
    legacy::NoRandom::install();
    macos9::Mac9Host::useLocalTime();

    macos9::Mac9Host host;
    legacy::Cli cli(host, macos9::Mac9Host::programFolder());

    Application(host, cli).run();
    return 0;
}
