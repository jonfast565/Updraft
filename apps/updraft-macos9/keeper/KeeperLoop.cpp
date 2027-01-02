#include "KeeperLoop.h"

#include "KeeperApp.h"
#include "MacApplication.h"
#include "MacFile.h"
#include "updraft/legacy/Keeper.h"

#include <AppleEvents.h>
#include <Events.h>
#include <Quickdraw.h>

using namespace updraft;

void KeeperLoop::run()
{
    AEInstallEventHandler(kCoreEventClass, kAEQuitApplication, NewAEEventHandlerUPP(&KeeperLoop::quitAsked), 0, false);

    while (!s_quit)
    {
        look();
        pause();
    }
}

void KeeperLoop::look()
{
    const bool runs = macos9::KeeperApp::running(macos9::MacFile::kCreator).has_value();
    FSSpec client;
    if (m_keeper.opens(runs, m_mark.read(), m_host.uptimeSeconds()) &&
        macos9::MacFile::spec(m_folder + ":Updraft", &client) == noErr)
    {
        macos9::MacApplication::start(client);
    }
}

void KeeperLoop::pause()
{
    const unsigned long until = TickCount() + legacy::Keeper::kOften * 60;
    EventRecord event;
    while (!s_quit && TickCount() < until)
    {
        if (WaitNextEvent(highLevelEventMask, &event, long(until - TickCount()), nullptr) &&
            event.what == kHighLevelEvent)
        {
            AEProcessAppleEvent(&event);
        }
    }
}
