// Updraft for Mac OS 9: the window and the engine in one application, because Mac OS 9 has no command line. Settings, records
// and private copies are in the application's folder. It checks when it opens; in the Startup Items folder that is once a day
// or so, and what the settings call automatic is installed then.
#include "Mac9Host.h"
#include "MacFile.h"
#include "MainWindow.h"
#include "NoRandom.h"

#include <cxxabi.h>
#include <exception>
#include <string>
#include <typeinfo>

#include <AppleEvents.h>
#include <Devices.h>
#include <Dialogs.h>
#include <Fonts.h>
#include <Menus.h>
#include <Processes.h>
#include <SegLoad.h>
#include <TextEdit.h>

using namespace updraft;

class Application {
public:
    static void start()
    {
        std::set_terminate(&Application::giveUp);
        MaxApplZone();   // the stack's size is in updraft.r
        InitGraf(&qd.thePort);
        InitFonts();
        InitWindows();
        InitMenus();
        TEInit();
        InitDialogs(nullptr);
        macos9::platinum::RegisterAppearanceClient();   // menus, alerts and the window as Mac OS 9 draws its own
        InitCursor();
        SetMenuBar(GetNewMBar(kMenuBar));
        AppendResMenu(GetMenuHandle(kAppleMenu), 'DRVR');
        DrawMenuBar();
        AEInstallEventHandler(kCoreEventClass, kAEQuitApplication, NewAEEventHandlerUPP(&Application::quitAsked), 0, false);
    }

    Application(macos9::Mac9Host &host, lite::Cli &cli) : m_window(cli)
    {
        host.onWorking = [this](const std::string &what) { m_window.working(what); };
    }

    void run()
    {
        EventRecord e;
        pump(e, 5);             // draw the window before the first check
        m_window.act(Action::Check);
        while (!s_quit) pump(e, 30);
    }

private:
    using Action = macos9::MainWindow::Action;
    enum { kMenuBar = 128, kAppleMenu = 128, kFileMenu = 129, kQuitItem = 5 };
    static constexpr struct { short item; Action action; } kItems[] = {{1, Action::Check}, {2, Action::Install}, {3, Action::UpdateAll}};

    // The C library would quit without a word.
    [[noreturn]] static void giveUp()
    {
        const std::type_info *kind = abi::__cxa_current_exception_type();
        const std::string why = kind ? kind->name() : "an error it did not expect";
        say("Updraft has to quit.", why, macos9::platinum::kStopAlert);
        ExitToShell();
        for (;;) {}
    }

    static void say(const std::string &what, const std::string &more, short kind)
    {
        Str255 text, explanation;
        short hit = 0;
        macos9::MacFile::pstring(what, text);
        macos9::MacFile::pstring(more, explanation);
        macos9::platinum::StandardAlert(kind, text, explanation, nullptr, &hit);
    }

    static pascal OSErr quitAsked(const AppleEvent *, AppleEvent *, long) { s_quit = true; return noErr; }

    void pump(EventRecord &e, long sleep)
    {
        if (WaitNextEvent(everyEvent, &e, sleep, nullptr)) handle(e);
    }

    void handle(EventRecord &e)
    {
        switch (e.what) {
        case mouseDown: return mouse(e);
        case keyDown:
        case autoKey: return key(e);
        case updateEvt: return m_window.update();
        case activateEvt: return m_window.activate(e.modifiers & activeFlag);
        case osEvt: return switched(e.message);
        case kHighLevelEvent: AEProcessAppleEvent(&e); return;
        default: return;
        }
    }

    // To another program or back: Mac OS 9 leaves the window's own activation to the program.
    void switched(unsigned long message)
    {
        constexpr unsigned long kSuspendOrResume = 1, kResume = 1;   // Apple's Events.h; Retro68's leaves them out
        if (message >> 24 == kSuspendOrResume) m_window.activate(message & kResume);
    }

    void mouse(EventRecord &e)
    {
        WindowPtr at = nullptr;
        const short part = FindWindow(e.where, &at);
        if (part == inMenuBar) return restItems(), menu(MenuSelect(e.where));
        if (part == inSysWindow) return SystemClick(&e, at);
        if (at != m_window.window()) return;
        if (part == inDrag) return DragWindow(at, e.where, &qd.screenBits.bounds);
        if (part == inGoAway) { s_quit = TrackGoAway(at, e.where); return; }
        if (part == inContent) m_window.click(e);
    }

    void key(const EventRecord &e)
    {
        const char c = char(e.message & charCodeMask);
        if (e.modifiers & cmdKey) return restItems(), menu(MenuKey(c));
        m_window.key(c);
    }

    void restItems() const
    {
        const MenuHandle file = GetMenuHandle(kFileMenu);
        for (const auto &i : kItems) m_window.can(i.action) ? EnableItem(file, i.item) : DisableItem(file, i.item);
    }

    void menu(long choice)
    {
        const short menu = short(choice >> 16), item = short(choice & 0xffff);
        if (menu == kAppleMenu && item == 1) about();
        else if (menu == kAppleMenu) openDeskAccessory(item);
        else if (menu == kFileMenu && item == kQuitItem) s_quit = true;
        HiliteMenu(0);
        for (const auto &i : kItems)
            if (menu == kFileMenu && item == i.item) m_window.act(i.action);
    }

    void about() { say("Updraft " UPDRAFT_VERSION, "for Mac OS 9", macos9::platinum::kNoteAlert); }

    static void openDeskAccessory(short item)
    {
        Str255 name;
        GetMenuItemText(GetMenuHandle(kAppleMenu), item, name);
        OpenDeskAcc(name);
    }

    macos9::MainWindow m_window;
    static inline bool s_quit = false;
};

int main()
{
    Application::start();
    lite::NoRandom::install();
    macos9::Mac9Host::useLocalTime();
    macos9::Mac9Host host;
    lite::Cli cli(host, macos9::Mac9Host::programFolder());
    Application(host, cli).run();
    return 0;
}
