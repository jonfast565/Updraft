#include "InstallerProgram.h"

#include "MacFile.h"
#include "MacSystem.h"
#include "Platinum.h"

#include <cxxabi.h>
#include <Dialogs.h>
#include <exception>
#include <Fonts.h>
#include <LowMem.h>
#include <Menus.h>
#include <Processes.h>
#include <SegLoad.h>
#include <TextEdit.h>
#include <typeinfo>

namespace updraft::macos9
{

void InstallerProgram::start()
{
    std::set_terminate(&InstallerProgram::giveUp);

#ifdef __m68k__ // more than the system gives; for PowerPC it is in installer.r
    constexpr long kStack = 128 * 1024;

    SetApplLimit(LMGetApplLimit() - kStack);
#endif
    MaxApplZone();
    InitGraf(&qd.thePort);
    InitFonts();
    InitWindows();
    InitMenus();
    TEInit();
    InitDialogs(nullptr);
    platinum::RegisterAppearanceClient();
    InitCursor();
    SetMenuBar(GetNewMBar(kMenuBar));
    AppendResMenu(GetMenuHandle(kAppleMenu), 'DRVR');

    constexpr short kInsertBelowOthers = -1; // Apple's kInsertHierarchicalMenu

    InsertMenu(NewMenu(InstallerWindow::kDisks, "\p"), kInsertBelowOthers);
    DrawMenuBar();

    if (!MacSystem::before7())
    {
        AEInstallEventHandler(kCoreEventClass, kAEQuitApplication, NewAEEventHandlerUPP(&InstallerProgram::quitAsked),
                              0, false);
    }
}

void InstallerProgram::run()
{
    constexpr long kPause = 30;
    while (!m_window.done())
    {
        EventRecord event;
        if (WaitNextEvent(everyEvent, &event, kPause, nullptr))
        {
            handle(event);
        }

        if (s_quit)
        {
            m_window.leave();
        }
    }

    const std::string folder = m_window.opens();
    const std::string why = folder.empty() ? std::string() : SetupSystem::open(folder);
    if (!why.empty())
    {
        say("Updraft doesn't open.", why, platinum::kCautionAlert);
    }
}

void InstallerProgram::giveUp()
{
    const std::type_info* kind = abi::__cxa_current_exception_type();

    say("The installer has to quit.", kind ? kind->name() : "an error it did not expect", platinum::kStopAlert);
    ExitToShell();

    for (;;)
    {
    }
}

void InstallerProgram::say(const std::string& what, const std::string& more, short kind)
{
    Str255 text;
    Str255 explanation;
    short hit = 0;

    MacFile::pstring(what, text);
    MacFile::pstring(more, explanation);
    platinum::StandardAlert(kind, text, explanation, nullptr, &hit);
}

void InstallerProgram::handle(EventRecord& e)
{
    WindowPtr at = nullptr;
    const short part = e.what == mouseDown ? FindWindow(e.where, &at) : short(inDesk);

    if (part == inMenuBar || (e.what == keyDown && e.modifiers & cmdKey))
    {
        restItems();
    }

    if (part == inMenuBar)
    {
        return menu(MenuSelect(e.where));
    }

    if (part == inSysWindow)
    {
        return SystemClick(&e, at);
    }

    if (e.what == kHighLevelEvent)
    {
        AEProcessAppleEvent(&e);
        return;
    }

    if (const long choice = e.what == keyDown && e.modifiers & cmdKey ? MenuKey(char(e.message & charCodeMask)) : 0;
        choice >> 16)
    {
        return menu(choice);
    }

    m_window.handle(e);
}

void InstallerProgram::restItems() const
{
    const MenuHandle file = GetMenuHandle(kFileMenu);

    m_window.canUninstall() ? EnableItem(file, kUninstallItem) : DisableItem(file, kUninstallItem);
}

void InstallerProgram::menu(long choice)
{
    const short menu = short(choice >> 16);
    const short item = short(choice & 0xffff);
    if (menu == kAppleMenu && item == 1)
    {
        say("Updraft Installer " UPDRAFT_VERSION, "for System 6 to Mac OS 9", platinum::kNoteAlert);
    }
    else if (menu == kAppleMenu && item > 1)
    {
        Str255 name;

        GetMenuItemText(GetMenuHandle(kAppleMenu), item, name);
        OpenDeskAcc(name);
    }
    else if (menu == kFileMenu && item == kUninstallItem)
    {
        m_window.uninstall();
    }
    else if (menu == kFileMenu && item == kQuitItem)
    {
        s_quit = true;
    }

    HiliteMenu(0);
}

} // namespace updraft::macos9
