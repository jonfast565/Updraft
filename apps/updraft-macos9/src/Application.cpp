#include "Application.h"

#include "Controls.h"
#include "KeeperApp.h"
#include "LastWords.h"
#include "Mac9Host.h"
#include "MacApplication.h"
#include "MacFile.h"
#include "MacInput.h"
#include "MacSystem.h"
#include "Question.h"
#include "SettingsWindow.h"

#include <exception>
#include <string>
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

void Application::start()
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
    placeHelp();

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

Application::Application(macos9::Mac9Host& host, legacy::Cli& cli)
    : m_window(cli, host, macos9::Mac9Host::programFolder()),
      m_host(host)
{
    host.onWorking = [this](const std::string& what)
    {
        if (m_window.isAsking())
        {
            EventRecord none;

            WaitNextEvent(0, &none, 0, nullptr); // the other programs' turn
            return;
        }

        m_window.working(what);
        breathe();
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

legacy::KeeperMark Application::mark()
{
    return { *s_host, macos9::Mac9Host::programFolder() };
}

void Application::begin()
{
    s_host = &m_host;
    mark().runs();
    macos9::KeeperApp::join(macos9::Mac9Host::programFolder());
}

void Application::run()
{
    EventRecord event;

    begin();

    pump(event, 5); // draw the window before the first check
    m_window.act(Action::Check);

    while (!s_quit)
    {
        if (m_window.isRenewed() && handOver())
        {
            return;
        }

        pump(event, 30);
        m_window.idle();
        m_window.watch();
    }

    mark().quit();
}

// Opens the version that took this one's place. False where the system can't, as System 6, or has no memory for both:
// then the window asks for it.
bool Application::handOver()
{
    FSSpec next;

    if (m_tried || macos9::MacFile::spec(m_host.program(), &next) != noErr)
    {
        return false;
    }

    m_tried = true;
    mark().replacing(); // the next one writes its own

    if (macos9::MacApplication::start(next).end != legacy::RunResult::End::NotStarted)
    {
        return true;
    }

    mark().runs();
    return false;
}

// Nobody may be there to answer: the alert goes by itself, and the keeper opens the client again.
void Application::giveUp()
{
    constexpr int kSeconds = 30;

    if (s_fell) // while it said so
    {
        ExitToShell();
    }

    s_fell = true;
    macos9::MacInput::stop();

    const std::string why = legacy::LastWords::why();

    if (s_host)
    {
        mark().fell(why);
    }

    macos9::Question::tell("Updraft has to quit.", why, kSeconds, macos9::platinum::kStopAlert);
    ExitToShell();

    for (;;)
    {
    }
}

void Application::say(const std::string& what, const std::string& more, short kind)
{
    Str255 text;
    Str255 explanation;
    short hit = 0;

    macos9::MacFile::pstring(what, text);
    macos9::MacFile::pstring(more, explanation);
    macos9::platinum::StandardAlert(kind, text, explanation, nullptr, &hit);
}

void Application::pump(EventRecord& e, long sleep)
{
    if (!WaitNextEvent(everyEvent, &e, sleep, nullptr))
    {
        return;
    }

    m_host.happened(&e, sizeof e);
    handle(e);
}

// The pages stay alive while the client works: somebody may want to stop it. During a session its banner has the
// events.
void Application::breathe()
{
    constexpr unsigned long kBetween = 10;

    if (TickCount() < m_nextBreath || m_host.screen()->shows())
    {
        return;
    }

    EventRecord e;
    GrafPtr before = nullptr;

    m_nextBreath = TickCount() + kBetween;
    GetPort(&before);

    if (WaitNextEvent(everyEvent, &e, 0, nullptr))
    {
        meanwhile(e);
    }

    m_window.idle();
    SetPort(before);
}

void Application::meanwhile(EventRecord& e)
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

    if (part == inContent && at == m_window.window())
    {
        return m_window.click(e); // what can't be done now rests
    }

    if (part == inSysWindow || part == inDrag || (e.what != mouseDown && e.what != keyDown && e.what != autoKey))
    {
        handle(e);
    }
}

// From System 7 on there is a Help menu that belongs to the system, before that only the Apple menu.
void Application::placeHelp()
{
    MenuHandle help = nullptr;

    if (macos9::MacSystem::before7() || HMGetHelpMenuHandle(&help) != noErr || !help)
    {
        return;
    }

    AppendMenu(help, "\pUpdraft Help/?");
    s_helpItem = CountMItems(help);
    DeleteMenuItem(GetMenuHandle(kAppleMenu), kAboutHelpItem);
}

bool Application::asksForHelp(short menu, short item)
{
    return s_helpItem ? menu == kHMHelpMenuID && item == s_helpItem : menu == kAppleMenu && item == kAboutHelpItem;
}

void Application::menuMeanwhile(long choice)
{
    const short menu = short(choice >> 16);
    const short item = short(choice & 0xffff);

    if (menu == kAppleMenu && item > 1 && !asksForHelp(menu, item))
    {
        openDeskAccessory(item);
    }

    if (menu == kFileMenu && item == kQuitItem)
    {
        s_quit = true;
    }

    HiliteMenu(0);
}

void Application::handle(EventRecord& e)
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

void Application::switched(unsigned long message)
{
    // Apple's Events.h; Retro68's leaves them out
    constexpr unsigned long kSuspendOrResume = 1;
    constexpr unsigned long kResume = 1;
    if (message >> 24 == kSuspendOrResume)
    {
        m_window.activate(message & kResume);
    }
}

void Application::mouse(EventRecord& e)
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

void Application::key(const EventRecord& e)
{
    const char c = char(e.message & charCodeMask);

    // with Command held, a Mac gives the character without Shift
    if (c == kHelpKey || ((e.modifiers & cmdKey) && (c == '?' || c == '/')))
    {
        return m_window.help();
    }

    if (e.modifiers & cmdKey)
    {
        return restItems(), menu(MenuKey(c));
    }

    m_window.key(c);
}

void Application::listChoices() const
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

void Application::restItems() const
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

void Application::menu(long choice)
{
    const short menu = short(choice >> 16);
    const short item = short(choice & 0xffff);

    if (menu == kAppleMenu && item == 1)
    {
        about();
    }
    else if (asksForHelp(menu, item))
    {
        m_window.help();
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
