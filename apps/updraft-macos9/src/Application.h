// +--------------------------------------------------------------------------------------------------+
// | File:        Application.h                                                                       |
// | Description: The Mac OS 9 client's application: its menus, events and the main window's actions. |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "Mac9Host.h"
#include "MainWindow.h"
#include "updraft/legacy/KeeperMark.h"

#include <cxxabi.h>
#include <string>
#include <vector>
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

class Application
{
public:
    static void start();

    Application(macos9::Mac9Host& host, legacy::Cli& cli);

    void run();

private:
    bool handOver();
    void begin(); // the keeper beside it knows from here on that it runs

    static constexpr short kInsertBelowOthers = -1; // Apple's kInsertHierarchicalMenu
    using Action = macos9::MainWindow::Action;

    enum
    {
        kMenuBar = 128,
        kAppleMenu = 128,
        kFileMenu = 129,
        kProductMenu = 130,
        kHistoryMenu = 131,
        kSoftwareMenu = 132,
        kAboutHelpItem = 2, // of the Apple menu, on System 6
        kPauseItem = 3,
        kFindItem = 5,
        kHelpItem = 7,
        kSettingsItem = 9,
        kQuitItem = 11,
        kSubjects = macos9::MainWindow::kSubjects,
        kFilters = 3,
        kCopyItem = 5,
        kIconsItem = 5,
        kListItem = 6,
        kShowAllItem = 11,
        kFilterMenu = 133
    }; // kFilterMenu and the next two: in the order of legacy::Shelf::By

    static constexpr short kHMHelpMenuID = -16490; // the system's own Help menu
    static constexpr char kHelpKey = 0x05;         // of the larger keyboards

    static constexpr struct
    {
        short menu;
        short item;
        Action action;
    } kItems[] =
    {
        { kFileMenu, 1, Action::Check },
        { kFileMenu, 2, Action::UpdateAll },
        { kFileMenu, 6, Action::End },
        { kFileMenu, kHelpItem, Action::Help },
        { kProductMenu, 1, Action::Install },
        { kProductMenu, 2, Action::NextWindow },
        { kProductMenu, 3, Action::AtTime },
        { kProductMenu, 5, Action::Skip },
        { kProductMenu, 6, Action::OfferAgain },
        { kProductMenu, 7, Action::Channel },
        { kProductMenu, 9, Action::Reinstall },
        { kProductMenu, 10, Action::RollBack },
        { kSoftwareMenu, 1, Action::Get },
        { kSoftwareMenu, 2, Action::Ask },
        { kSoftwareMenu, 3, Action::Remove }
    };

    // The C library would quit without a word.
    [[noreturn]] static void giveUp();

    static void say(const std::string& what, const std::string& more, short kind);
    static legacy::KeeperMark mark();

    static pascal OSErr quitAsked(const AppleEvent*, AppleEvent*, long)
    {
        s_quit = true;
        return noErr;
    }

    void pump(EventRecord& e, long sleep);

    // While somebody else sees this screen, the engine is at work: Updraft can be quit and moved, and everything else
    // on this Mac used.
    void meanwhile(EventRecord& e);

    void breathe();

    static void placeHelp(); // the item that opens our help
    static bool asksForHelp(short menu, short item);
    void menuMeanwhile(long choice);

    void handle(EventRecord& e);

    // To another program or back: Mac OS 9 leaves the window's own activation to the program.
    void switched(unsigned long message);

    void mouse(EventRecord& e);

    void key(const EventRecord& e);

    static std::vector<std::string> withDots(std::vector<std::string> names)
    {
        for (std::string& n : names)
        {
            n += "\xC9";
        }

        return names;
    }

    void listChoices() const;

    void restItems() const;

    void menu(long choice);

    void about() { say("Updraft " UPDRAFT_VERSION, "for System 6 to Mac OS 9", macos9::platinum::kNoteAlert); }

    static void openDeskAccessory(short item)
    {
        Str255 name;

        GetMenuItemText(GetMenuHandle(kAppleMenu), item, name);
        OpenDeskAcc(name);
    }

    macos9::MainWindow m_window;
    macos9::Mac9Host& m_host;
    bool m_tried = false;           // to open the version after this one
    unsigned long m_nextBreath = 0; // in ticks
    static inline bool s_quit = false;
    static inline bool s_fell = false;
    static inline macos9::Mac9Host* s_host = nullptr; // for giveUp()
    static inline short s_helpItem = 0;               // in the system's Help menu; 0: there is none
};
