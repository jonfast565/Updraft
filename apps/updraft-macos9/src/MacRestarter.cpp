#include "MacRestarter.h"

#include "KeeperApp.h"
#include "MacSystem.h"

#include <AppleEvents.h>

namespace updraft::macos9
{

std::string MacRestarter::restart()
{
    if (MacSystem::before7() || !askFinder())
    {
        ShutDwnStart();
    }

    return {};
}

bool MacRestarter::askFinder()
{
    constexpr OSType kFinder = 'MACS';
    constexpr AEEventID kRestart = 'rest';
    constexpr AESendMode kNeverInteract = 0x10;
    constexpr short kOwnNumber = -1; // kAutoGenerateReturnID
    auto finder = KeeperApp::running(kFinder);
    AEDesc to = {};
    AppleEvent event = {};
    AppleEvent answer = {};

    if (!finder || AECreateDesc(typeProcessSerialNumber, &*finder, sizeof *finder, &to) != noErr)
    {
        return false;
    }

    const bool made = AECreateAppleEvent(kAEFinderEvents, kRestart, &to, kOwnNumber, 0, &event) == noErr;

    AEDisposeDesc(&to);

    if (!made)
    {
        return false;
    }

    const OSErr error = AESend(&event, &answer, kAENoReply | kNeverInteract, 0, -1, nullptr, nullptr);

    AEDisposeDesc(&event);
    return error == noErr;
}

} // namespace updraft::macos9
