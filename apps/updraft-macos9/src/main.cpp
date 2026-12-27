// Updraft for System 6 to Mac OS 9: the window and the engine in one application, because there is no command line. Settings, records
// and private copies are in the application's folder. It checks when it opens; in the Startup Items folder that is once a day
// or so, and what the settings call automatic is installed then.
#include "Controls.h"
#include "Mac9Host.h"
#include "MacFile.h"
#include "MacInput.h"
#include "MacSystem.h"
#include "MainWindow.h"
#include "NoRandom.h"
#include "SettingsWindow.h"

#include <cxxabi.h>
#include <exception>
#include <string>
#include <typeinfo>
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
    static void start()
    {
        std::set_terminate(&Application::giveUp);
#ifdef __m68k__ // 8 to 32 KB is what the system gives, and a signature inside a desktop session needs more; for PowerPC it is in updraft.r
        constexpr long kStack = 256 * 1024;
        SetApplLimit(LMGetApplLimit() - kStack);
#endif
        MaxApplZone();
        InitGraf(&qd.thePort);
        InitFonts();
        InitWindows();
        InitMenus();
        TEInit();
        InitDialogs(nullptr);
        macos9::platinum::RegisterAppearanceClient(); // menus, alerts and the window as Mac OS 9 draws its own
        InitCursor();
        SetMenuBar(GetNewMBar(kMenuBar));
        AppendResMenu(GetMenuHandle(kAppleMenu), 'DRVR');

        for (short i = 0; i < legacy::Shelf::kFilters; ++i)
        {
            InsertMenu(NewMenu(short(kFilterMenu + i), "\p"), kInsertBelowOthers);
        }

        for (const short id : { short(kSubjects), macos9::SettingsWindow::kChoices })
        {
            InsertMenu(NewMenu(id, "\p"), kInsertBelowOthers);
        }

        macos9::Controls::list(GetMenuHandle(kSubjects), withDots(legacy::Contents::subjects()), -1);
        DrawMenuBar();

        if (!macos9::MacSystem::before7())
        {
            AEInstallEventHandler(kCoreEventClass, kAEQuitApplication, NewAEEventHandlerUPP(&Application::quitAsked), 0,
                                  false);
        }
    }

    Application(macos9::Mac9Host& host, legacy::Cli& cli)
        : m_window(cli, host, macos9::Mac9Host::programFolder()),
          m_host(host)
    {
        host.onWorking = [this](const std::string& what)
        {
            m_window.working(what);
        };

        host.onProgress = [this](int percent)
        {
            m_window.progress(percent);
        };

        host.onStep = [this](const legacy::Step& step)
        {
            m_window.step(step);
        };

        host.screen()->onEvent = [this](EventRecord& e)
        {
            meanwhile(e);
        };

        host.screen()->quits = []
        {
            return s_quit;
        };
    }

    void run()
    {
        EventRecord e;
        pump(e, 5); // draw the window before the first check
        m_window.act(Action::Check);

        while (!s_quit)
        {
            pump(e, 30);
            m_window.idle();
        }
    }

private:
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

    static constexpr struct
    {
        short menu, item;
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
    [[noreturn]] static void giveUp()
    {
        macos9::MacInput::stop();
        const std::type_info* kind = abi::__cxa_current_exception_type();
        const std::string why = kind ? kind->name() : "an error it did not expect";
        say("Updraft has to quit.", why, macos9::platinum::kStopAlert);
        ExitToShell();

        for (;;)
        {
        }
    }

    static void say(const std::string& what, const std::string& more, short kind)
    {
        Str255 text, explanation;
        short hit = 0;
        macos9::MacFile::pstring(what, text);
        macos9::MacFile::pstring(more, explanation);
        macos9::platinum::StandardAlert(kind, text, explanation, nullptr, &hit);
    }

    static pascal OSErr quitAsked(const AppleEvent*, AppleEvent*, long)
    {
        s_quit = true;
        return noErr;
    }

    void pump(EventRecord& e, long sleep)
    {
        if (!WaitNextEvent(everyEvent, &e, sleep, nullptr))
        {
            return;
        }

        m_host.happened(&e, sizeof e);
        handle(e);
    }

    // While somebody else sees this screen, the engine is at work: Updraft can be quit and moved, and everything else on this Mac used.
    void meanwhile(EventRecord& e)
    {
        m_host.happened(&e, sizeof e);
        WindowPtr at = nullptr;
        const short part = e.what == mouseDown ? FindWindow(e.where, &at) : short(inDesk);

        if (part == inMenuBar)
        {
            return menuMeanwhile(MenuSelect(e.where));
        }

        if (e.what == keyDown && e.modifiers & cmdKey)
        {
            return menuMeanwhile(MenuKey(char(e.message & charCodeMask)));
        }

        if (part == inSysWindow || part == inDrag || (e.what != mouseDown && e.what != keyDown && e.what != autoKey))
        {
            handle(e);
        }
    }

    void menuMeanwhile(long choice)
    {
        const short menu = short(choice >> 16), item = short(choice & 0xffff);

        if (menu == kAppleMenu && item > 1)
        {
            openDeskAccessory(item);
        }

        if (menu == kFileMenu && item == kQuitItem)
        {
            s_quit = true;
        }

        HiliteMenu(0);
    }

    void handle(EventRecord& e)
    {
        switch (e.what)
        {
        case mouseDown:
            return mouse(e);
        case keyDown:
        case autoKey:
            return key(e);
        case updateEvt:
            return m_window.update();
        case activateEvt:
            return m_window.activate(e.modifiers & activeFlag);
        case osEvt:
            return switched(e.message);
        case kHighLevelEvent:
            AEProcessAppleEvent(&e);
            return;
        default:
            return;
        }
    }

    // To another program or back: Mac OS 9 leaves the window's own activation to the program.
    void switched(unsigned long message)
    {
        constexpr unsigned long kSuspendOrResume = 1, kResume = 1; // Apple's Events.h; Retro68's leaves them out
        if (message >> 24 == kSuspendOrResume)
        {
            m_window.activate(message & kResume);
        }
    }

    void mouse(EventRecord& e)
    {
        WindowPtr at = nullptr;
        const short part = FindWindow(e.where, &at);

        if (part == inMenuBar)
        {
            return restItems(), menu(MenuSelect(e.where));
        }

        if (part == inSysWindow)
        {
            return SystemClick(&e, at);
        }

        if (at != m_window.window())
        {
            return;
        }

        if (part == inDrag)
        {
            return DragWindow(at, e.where, &qd.screenBits.bounds);
        }

        if (part == inGoAway)
        {
            s_quit = TrackGoAway(at, e.where);
            return;
        }

        if (part == inContent)
        {
            m_window.click(e);
        }
    }

    void key(const EventRecord& e)
    {
        const char c = char(e.message & charCodeMask);

        if (e.modifiers & cmdKey)
        {
            return restItems(), menu(MenuKey(c));
        }

        m_window.key(c);
    }

    static std::vector<std::string> withDots(std::vector<std::string> names)
    {
        for (std::string& n : names)
        {
            n += "\xC9";
        }

        return names;
    }

    void listChoices() const
    {
        const legacy::Shelf& shelf = m_window.contents().shelf();

        for (int i = 0; i < legacy::Shelf::kFilters; ++i)
        {
            macos9::Controls::list(GetMenuHandle(short(kFilterMenu + i)), shelf.choices(legacy::Shelf::By(i)),
                                   shelf.filter(legacy::Shelf::By(i)));
        }

        CheckItem(GetMenuHandle(kSoftwareMenu), kIconsItem, shelf.icons());
        CheckItem(GetMenuHandle(kSoftwareMenu), kListItem, !shelf.icons());
    }

    void restItems() const
    {
        listChoices();
        const auto rest = [](MenuHandle menu, short item, bool can)
        {
            can ? EnableItem(menu, item) : DisableItem(menu, item);
        };

        for (const auto& i : kItems)
        {
            rest(GetMenuHandle(i.menu), i.item, m_window.can(i.action));
        }

        rest(GetMenuHandle(kFileMenu), kSettingsItem, !m_window.contents().isBusy());
        CheckItem(GetMenuHandle(kFileMenu), kPauseItem, m_window.contents().isPaused());

        for (short i = 1; i <= kFilters; ++i)
        {
            CheckItem(GetMenuHandle(kHistoryMenu), i, int(m_window.contents().filter()) == i - 1);
        }

        rest(GetMenuHandle(kHistoryMenu), kCopyItem, m_window.canCopy());
    }

    void menu(long choice)
    {
        const short menu = short(choice >> 16), item = short(choice & 0xffff);

        if (menu == kAppleMenu && item == 1)
        {
            about();
        }
        else if (menu == kAppleMenu)
        {
            openDeskAccessory(item);
        }
        else if (menu == kFileMenu && item == kQuitItem)
        {
            s_quit = true;
        }

        HiliteMenu(0);

        for (const auto& i : kItems)
        {
            if (menu == i.menu && item == i.item && i.action != Action::Help)
            {
                return m_window.act(i.action);
            }
        }

        if (menu == kSubjects && item > 0)
        {
            return m_window.askForHelp(item - 1);
        }

        if (menu == kFileMenu && item == kPauseItem)
        {
            m_window.act(m_window.contents().isPaused() ? Action::Resume : Action::Pause);
        }

        if (menu == kSoftwareMenu && (item == kIconsItem || item == kListItem))
        {
            m_window.shelf().icons(item == kIconsItem);
        }

        if (menu == kFileMenu && item == kFindItem)
        {
            m_window.find();
        }

        if (menu == kFileMenu && item == kSettingsItem)
        {
            m_window.settings();
        }

        if (menu == kSoftwareMenu && item == kShowAllItem)
        {
            m_window.shelf().showAll();
        }

        if (menu >= kFilterMenu && menu < kFilterMenu + legacy::Shelf::kFilters && item > 0)
        {
            m_window.shelf().filter(legacy::Shelf::By(menu - kFilterMenu), item - 1);
        }

        if (menu == kHistoryMenu && item == kCopyItem)
        {
            m_window.copy();
        }

        if (menu == kHistoryMenu && item >= 1 && item <= kFilters)
        {
            m_window.filter(legacy::Contents::Filter(item - 1));
        }
    }

    void about() { say("Updraft " UPDRAFT_VERSION, "for System 6 to Mac OS 9", macos9::platinum::kNoteAlert); }

    static void openDeskAccessory(short item)
    {
        Str255 name;
        GetMenuItemText(GetMenuHandle(kAppleMenu), item, name);
        OpenDeskAcc(name);
    }

    macos9::MainWindow m_window;
    macos9::Mac9Host& m_host;
    static inline bool s_quit = false;
};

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
