// The X11 backend's hold against a real X server whose only mouse and keyboard are made up (run.sh). It checks what the server's own pointer and
// keyboard do, as every other program there sees them.
#include "Hand.h"
#include "updraft/desk/Desktop.h"

#include <X11/Xlib.h>

#include <atomic>
#include <cstdio>
#include <memory>

#include <signal.h>
#include <sys/wait.h>

using namespace updraft::desk;
using holdtest::Hand;

namespace
{

struct Seen
{
    ::Display* d = XOpenDisplay(nullptr);

    std::pair<int, int> pointer() const
    {
        std::this_thread::sleep_for(std::chrono::milliseconds(80));
        ::Window a, b;
        int x = 0, y = 0, c, e;
        unsigned m;
        XQueryPointer(d, DefaultRootWindow(d), &a, &b, &x, &y, &c, &e, &m);
        return { x, y };
    }

    bool anyKey() const
    {
        std::this_thread::sleep_for(std::chrono::milliseconds(80));
        char keys[32];
        XQueryKeymap(d, keys);

        for (const char k : keys)
        {
            if (k)
            {
                return true;
            }
        }

        return false;
    }
};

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

} // namespace

int main(int argc, char** argv)
{
    if (argc < 2)
    {
        return 2;
    }

    if (std::string(argv[1]) == "--hold")
    {
        const auto d = Backends::make({});

        std::string err;
        if (!d->open(Scope::Control, &err))
        {
            return 3;
        }

        for (;;)
        {
            d->holdLocal(true);
            std::this_thread::sleep_for(std::chrono::milliseconds(200));
        }
    }

    const Hand mouse("Made-up mouse", false, argv[1]), keys("Made-up keyboard", true, argv[1]);

    if (!mouse.ok() || !keys.ok())
    {
        std::puts("no uinput here");
        return 2;
    }

    // the server is started by run.sh once the nodes are there
    std::printf("NODES %s %s\n", mouse.node.c_str(), keys.node.c_str());
    std::fflush(stdout);
    Seen s;

    for (int i = 0; i < 200 && !s.d; ++i)
    {
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
        s.d = XOpenDisplay(nullptr);
    }

    if (!s.d)
    {
        std::puts("no X server");
        return 2;
    }

    std::string err;
    const auto desktop = Backends::make({});
    std::atomic<int> out{ 0 };
    desktop->onEnded(
        [&](const std::string& why)
        {
            if (why == "ended-here")
            {
                ++out;
            }
        });
    check(desktop->backend() == "x11" && desktop->open(Scope::Control, &err), "opens for control");

    const auto before = s.pointer();
    mouse.move(40, 30);
    const auto moved = s.pointer();
    check(moved != before, "the hand moves the pointer");
    keys.key(KEY_LEFTSHIFT, true);
    check(s.anyKey(), "a key of the hand is down");
    std::this_thread::sleep_for(std::chrono::milliseconds(700));

    for (int i = 0; i < 20; ++i)
    {
        desktop->holdLocal(true);
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
    }

    check(desktop->holdLocal(true) == LocalInput::Free, "nothing is held while that key is down");
    keys.key(KEY_LEFTSHIFT, false);
    check(until(*desktop, LocalInput::Held) == LocalInput::Held && !s.anyKey(),
          "held once it is up, and it is up for everybody");

    const auto still = s.pointer();
    mouse.move(60, 60);
    keys.key(KEY_A, true);
    check(s.pointer() == still && !s.anyKey(), "the hand moves and types nothing");
    keys.key(KEY_A, false);
    desktop->inject(InputEvent::move(0, 0.25, 0.25), &err);
    check(s.pointer() != still, "whoever controls it still moves the pointer");
    const auto last = desktop->lastLocalInput();
    mouse.move(5, 5);
    s.pointer();
    check(desktop->lastLocalInput() == last, "what is held doesn't count as somebody's input");

    desktop->holdLocal(false);
    const auto free = s.pointer();
    mouse.move(20, 20);
    check(s.pointer() != free, "given back when it is let go");
    keys.press(KEY_A);
    check(!s.anyKey(), "and no key is left down");

    check(until(*desktop, LocalInput::Held) == LocalInput::Held, "held again");

    for (int i = 0; i < 3; ++i)
    {
        keys.press(KEY_ESC);
        std::this_thread::sleep_for(std::chrono::milliseconds(60));
    }

    const auto freed = s.pointer();
    mouse.move(-30, -20);
    check(out == 1 && s.pointer() != freed, "Escape three times gives it back and says so once");

    desktop->holdLocal(false);
    check(until(*desktop, LocalInput::Held) == LocalInput::Held, "held for the lapse");
    std::this_thread::sleep_for(std::chrono::milliseconds(5600));
    const auto lapsed = s.pointer();
    mouse.move(15, 15);
    check(s.pointer() != lapsed, "it lapses when nobody renews it");

    // a program that is killed while it holds
    if (const pid_t child = ::fork(); child == 0)
    {
        ::execl("/proc/self/exe", argv[0], "--hold", nullptr);
        ::_exit(9);
    }
    else
    {
        std::this_thread::sleep_for(std::chrono::milliseconds(2500));
        const auto at = s.pointer();
        mouse.move(25, 25);
        check(s.pointer() == at, "another process holds it");
        ::kill(child, SIGKILL);
        ::waitpid(child, nullptr, 0);
        const auto dead = s.pointer();
        mouse.move(25, 25);
        check(s.pointer() != dead, "killed, it holds nothing");
    }

    std::printf("%d failed\n", failed);
    return failed != 0;
}
