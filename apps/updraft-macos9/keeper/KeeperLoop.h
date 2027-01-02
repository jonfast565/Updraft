// +--------------------------------------------------------------------------------------------------+
// | File:        KeeperLoop.h                                                                        |
// | Description: Its loop, until somebody asks it to quit: the system does before it goes down, and  |
// |              the installer.                                                                      |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "KeeperHost.h"
#include "updraft/legacy/Keeper.h"
#include "updraft/legacy/KeeperMark.h"

#include <Files.h>
#include <AppleEvents.h>
#ifdef _WIN32
#include <windows.h>
#include <winevt.h>
#include <winsvc.h>
#endif
#include <Quickdraw.h>

using namespace updraft;

// Its loop, until somebody asks it to quit: the system does before it goes down, and the installer.
class KeeperLoop
{
public:
    void run();

private:
    static pascal OSErr quitAsked(const AppleEvent*, AppleEvent*, long)
    {
        s_quit = true;
        return noErr;
    }

    void look();

    static void pause();

    macos9::KeeperHost m_host;
    const std::string m_folder = macos9::Mac9Files::programFolder();
    legacy::KeeperMark m_mark{ m_host, m_folder };
    legacy::Keeper m_keeper;
    static inline bool s_quit = false;
};
