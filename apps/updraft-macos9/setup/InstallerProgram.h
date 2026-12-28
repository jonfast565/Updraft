// +--------------------------------------------------------------------------------------------------+
// | File:        InstallerProgram.h                                                                  |
// | Description: The installer as an application: its menus and its events.                          |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "InstallerWindow.h"

#include <AppleEvents.h>
#include <Events.h>
#include <string>

namespace updraft::macos9
{

// The installer as an application: its menus and its events.
class InstallerProgram
{
public:
    explicit InstallerProgram(const std::string& file)
        : m_window(file)
    {}

    static void start(); // the system's parts, before anything else

    void run();

private:
    enum
    {
        kMenuBar = 128,
        kAppleMenu = 128,
        kFileMenu = 129,
        kUninstallItem = 1,
        kQuitItem = 3
    };

    [[noreturn]] static void giveUp(); // the C library would quit without a word
    static void say(const std::string& what, const std::string& more, short kind);

    static pascal OSErr quitAsked(const AppleEvent*, AppleEvent*, long)
    {
        s_quit = true;
        return noErr;
    }

    void handle(EventRecord& e);
    void restItems() const;
    void menu(long choice);

    static inline bool s_quit = false;
    InstallerWindow m_window;
};

} // namespace updraft::macos9
