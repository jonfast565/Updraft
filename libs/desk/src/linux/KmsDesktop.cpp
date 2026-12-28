// Linux without anybody there: the picture from the kernel, input through the kernel, as root (KmsScreen,
// UinputDevice).
#include "KmsDesktop.h"

#include "EvdevHold.h"
#include "KmsScreen.h"
#include "SeatState.h"
#include "UinputDevice.h"
#include "updraft/desk/Picture.h"

#include <algorithm>
#include <cmath>
#include <mutex>
#include <thread>
#include <tuple>

namespace updraft::desk
{

Permissions KmsDesktop::permissions()
{
    const std::lock_guard lock(m_look);

    if (m_why.empty() && asleep())
    {
        return { "unsupported: no monitor shows anything", "", false, false };
    }

    return { m_why, "", false, false };
}

SessionState KmsDesktop::sessionState()
{
    if (Clock::now() - m_since < kWakesWithin)
    {
        // not known yet: a monitor that slept is waking up
        const std::lock_guard lock(m_look);

        if (m_why.empty() && asleep())
        {
            return SessionState::Unknown;
        }
    }

    return m_seat.state();
}

bool KmsDesktop::open(Scope scope, std::string* err)
{
    if (!m_screen)
    {
        *err = m_why;

        return false;
    }

    if (scope == Scope::Control && !m_input.open(err))
    {
        return false;
    }

    m_open = true;
    return true;
}

void KmsDesktop::close()
{
    m_hold.stop();
    stopCapture();
    releaseAll();

    const std::lock_guard lock(m_lock);

    m_input.close();
    m_open = false;
}

std::vector<Display> KmsDesktop::displays()
{
    const std::lock_guard lock(m_look);
    auto all = m_screen ? m_screen->displays() : std::vector<Display>{};

    m_sizes.clear();

    for (const Display& d : all)
    {
        m_sizes.emplace_back(d.width, d.height);
    }

    return all;
}

bool KmsDesktop::startCapture(int display, int maxFps, FrameSink sink, std::string* err)
{
    stopCapture();

    if (!m_open || display < 0 || std::size_t(display) >= displays().size())
    {
        *err = "no such display";

        return false;
    }

    m_capturing = true;

    auto work = [this, display, fps = std::min(maxFps, kMostFps), sink = std::move(sink),
                 apart = ApartPointer(m_pointerSink)]() mutable
    {
        capture(display, fps, sink, apart);
    };

    m_thread = std::thread(std::move(work));
    return true;
}

bool KmsDesktop::inject(const InputEvent& e, std::string* err)
{
    const std::lock_guard lock(m_lock);

    if (!m_input.isOpen())
    {
        *err = "the desktop is not open";

        return false;
    }

    InputEvent at = e;

    if (e.kind == InputEvent::Kind::Move)
    {
        const std::lock_guard look(m_look);

        std::tie(at.x, at.y) = UinputDevice::place(m_sizes, e);
        m_put = { e.display, e.x, e.y, Clock::now() };
    }

    if (!m_input.send(at, err))
    {
        return false;
    }

    m_held.note(e);
    return true;
}

void KmsDesktop::releaseAll()
{
    const std::lock_guard lock(m_lock);

    std::string ignored;
    for (const InputEvent& e : m_held.takeReleases())
    {
        if (m_input.isOpen())
        {
            m_input.send(e, &ignored);
        }
    }
}

void KmsDesktop::outWanted()
{
    EndedFn f;

    {
        const std::lock_guard lock(m_lock);

        f = m_ended;
    }

    if (f)
    {
        f("ended-here");
    }
}

bool KmsDesktop::asleep()
{
    if (!m_screen || !m_screen->displays().empty())
    {
        return false;
    }

    m_waker.nudge();
    return true;
}

void KmsDesktop::capture(int display, int fps, const FrameSink& sink, ApartPointer& apart)
{
    std::string why;
    const auto screen = KmsScreen::open(&why);
    const auto every = std::chrono::duration_cast<Clock::duration>(std::chrono::duration<double>(1.0 / fps));
    std::shared_ptr<Picture> last;
    auto seen = Clock::now();
    while (screen && m_capturing)
    {
        const auto began = Clock::now();

        why.clear();

        KmsScreen::Pointer pointer;
        auto now = screen->grab(display, &why, apart ? &pointer : nullptr);

        if (now && apart)
        {
            apart.look(pointer, lastPut(), display, now->width(), now->height());
        }

        if (now)
        {
            seen = began;
        }
        else if (!why.empty())
        {
            m_waker.nudge();
        }

        if (!now && !why.empty() && Clock::now() - seen > kPatience)
        {
            break;
        }

        if (now && !same(last.get(), *now))
        {
            last = now;
            sink({ now, {}, began });
        }

        std::this_thread::sleep_until(began + every);
    }

    EndedFn f;

    {
        const std::lock_guard lock(m_lock);

        f = m_ended;
    }

    if (m_capturing && f)
    {
        f("capture");
    }
}

std::unique_ptr<Desktop> Backends::unattended()
{
    return std::make_unique<KmsDesktop>();
}

} // namespace updraft::desk
