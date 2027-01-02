// Updraft Keeper: sits beside Updraft without a window of its own, and opens it again when it is gone
// (legacy::Keeper). System 7 to Mac OS 9.
#include "KeeperApp.h"
#include "KeeperHost.h"
#include "KeeperLoop.h"
#include "MacApplication.h"
#include "MacFile.h"
#include "NoRandom.h"
#include "updraft/legacy/Keeper.h"
#include "updraft/legacy/KeeperMark.h"

#include <AppleEvents.h>
#include <Events.h>
#include <Quickdraw.h>

using namespace updraft;

int main()
{
    macos9::Mac9Files::programPath(); // before another file is opened
    MaxApplZone();
    InitGraf(&qd.thePort);
    legacy::NoRandom::install();

    if (!macos9::KeeperApp::running(macos9::KeeperApp::kCreator)) // one is enough
    {
        KeeperLoop().run();
    }

    return 0;
}
