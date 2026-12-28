// The X11 backend's hold against a real X server whose only mouse and keyboard are made up (run.sh). It checks what the
// server's own pointer and keyboard do, as every other program there sees them.
#include "Hand.h"
#include "Seen.h"
#include "updraft/desk/Backends.h"
#include "updraft/desk/Desktop.h"

#include <X11/Xlib.h>
#include <atomic>
#include <cstdio>
#include <sys/wait.h>
#include <thread>

using namespace updraft::desk;
using holdtest::Hand;

namespace
{

int failed = 0;

void check(bool ok, const char* what)
{
    std::printf("%s  %s\n", ok ? "ok  " : "FAIL", what);
    std::fflush(stdout);
    failed += !ok;
}

LocalInput until(Desktop& d, LocalInput wanted)
{
    LocalInput now = LocalInput::Free;

    for (int i = 0; i < 40 && (now = d.holdLocal(true)) != wanted; ++i)
    {
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
    }

    return now;
}

}

int main(int argc, char** argv)
{
    if (argc < 2)
    {
        return 2;
    }

    if (std::string(argv[1]) == "--hold")
    {
        const auto backends = Backends::make({});

        std::string err;
        if (!backends->open(Scope::Control, &err))
        {
            return 3;
        }

        for (;;)
        {
            backends->holdLocal(true);
            std::this_thread::sleep_for(std::chrono::milliseconds(200));
        }
    }

    const Hand mouse("Made-up mouse", false, argv[1]);
    const Hand keys("Made-up keyboard", true, argv[1]);

    if (!mouse.ok() || !keys.ok())
    {
        std::puts("no uinput here");
        return 2;
    }

    // the server is started by run.sh once the nodes are there
    std::printf("NODES %s %s\n", mouse.node.c_str(), keys.node.c_str());
    std::fflush(stdout);

    Seen seen;

    for (int i = 0; i < 200 && !seen.d; ++i)
    {
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
        seen.d = XOpenDisplay(nullptr);
    }

    if (!seen.d)
    {
        std::puts("no X server");
        return 2;
    }

    std::string err;
    const auto desktop = Backends::make({});
    std::atomic<int> out{ 0 };

    const auto reason = [&](const std::string& why)
    {
        if (why == "ended-here")
        {
            ++out;
        }
    };

    desktop->onEnded(reason);
    check(desktop->backend() == "x11" && desktop->open(Scope::Control, &err), "opens for control");

    const auto before = seen.pointer();

    mouse.move(40, 30);

    const auto moved = seen.pointer();

    check(moved != before, "the hand moves the pointer");
    keys.key(KEY_LEFTSHIFT, true);
    check(seen.anyKey(), "a key of the hand is down");
    std::this_thread::sleep_for(std::chrono::milliseconds(700));

    for (int i = 0; i < 20; ++i)
    {
        desktop->holdLocal(true);
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
    }

    check(desktop->holdLocal(true) == LocalInput::Free, "nothing is held while that key is down");
    keys.key(KEY_LEFTSHIFT, false);
    check(until(*desktop, LocalInput::Held) == LocalInput::Held && !seen.anyKey(),
          "held once it is up, and it is up for everybody");

    const auto still = seen.pointer();

    mouse.move(60, 60);
    keys.key(KEY_A, true);
    check(seen.pointer() == still && !seen.anyKey(), "the hand moves and types nothing");
    keys.key(KEY_A, false);
    desktop->inject(InputEvent::move(0, 0.25, 0.25), &err);
    check(seen.pointer() != still, "whoever controls it still moves the pointer");

    const auto last = desktop->lastLocalInput();

    mouse.move(5, 5);
    seen.pointer();
    check(desktop->lastLocalInput() == last, "what is held doesn't count as somebody's input");

    desktop->holdLocal(false);

    const auto free = seen.pointer();

    mouse.move(20, 20);
    check(seen.pointer() != free, "given back when it is let go");
    keys.press(KEY_A);
    check(!seen.anyKey(), "and no key is left down");

    check(until(*desktop, LocalInput::Held) == LocalInput::Held, "held again");

    for (int i = 0; i < 3; ++i)
    {
        keys.press(KEY_ESC);
        std::this_thread::sleep_for(std::chrono::milliseconds(60));
    }

    const auto freed = seen.pointer();

    mouse.move(-30, -20);
    check(out == 1 && seen.pointer() != freed, "Escape three times gives it back and says so once");

    desktop->holdLocal(false);
    check(until(*desktop, LocalInput::Held) == LocalInput::Held, "held for the lapse");
    std::this_thread::sleep_for(std::chrono::milliseconds(5600));

    const auto lapsed = seen.pointer();

    mouse.move(15, 15);
    check(seen.pointer() != lapsed, "it lapses when nobody renews it");

    // a program that is killed while it holds
    if (const pid_t child = ::fork(); child == 0)
    {
        ::execl("/proc/self/exe", argv[0], "--hold", nullptr);
        ::_exit(9);
    }
    else
    {
        std::this_thread::sleep_for(std::chrono::milliseconds(2500));

        const auto at = seen.pointer();

        mouse.move(25, 25);
        check(seen.pointer() == at, "another process holds it");
        ::kill(child, SIGKILL);
        ::waitpid(child, nullptr, 0);

        const auto dead = seen.pointer();

        mouse.move(25, 25);
        check(seen.pointer() != dead, "killed, it holds nothing");
    }

    std::printf("%d failed\n", failed);
    return failed != 0;
}
