// Linux without anybody there: the picture from the kernel, input through the kernel, as root (KmsScreen, UinputDevice).
#include "EvdevHold.h"
#include "KmsScreen.h"
#include "PointerTeller.h"
#include "SeatState.h"
#include "UinputDevice.h"

#include <atomic>
#include <cmath>
#include <mutex>
#include <thread>

namespace updraft::desk
{

namespace
{

class KmsDesktop final : public Desktop
{
public:
    KmsDesktop()
        : m_since(Clock::now())
    {
        m_screen = KmsScreen::open(&m_why);
    }

    ~KmsDesktop() override { close(); }

    std::string backend() const override { return "kms"; }

    Permissions permissions() override
    {
        const std::lock_guard lock(m_look);

        if (m_why.empty() && asleep())
        {
            return { "unsupported: no monitor shows anything", "", false, false };
        }

        return { m_why, "", false, false };
    }

    SessionState sessionState() override
    {
        if (Clock::now() - m_since < kWakesWithin)
        { // not known yet: a monitor that slept is waking up
            const std::lock_guard lock(m_look);

            if (m_why.empty() && asleep())
            {
                return SessionState::Unknown;
            }
        }

        return m_seat.state();
    }

    bool open(Scope scope, std::string* err) override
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

    LocalInput holdLocal(bool on) override { return m_hold.hold(on); }

    void close() override
    {
        m_hold.stop();
        stopCapture();
        releaseAll();
        const std::lock_guard lock(m_lock);
        m_input.close();
        m_open = false;
    }

    std::vector<Display> displays() override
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

    // The kernel tells nobody that the picture changed, so it is looked at, and passed on only when it did.
    bool startCapture(int display, int maxFps, FrameSink sink, std::string* err) override
    {
        stopCapture();

        if (!m_open || display < 0 || std::size_t(display) >= displays().size())
        {
            *err = "no such display";
            return false;
        }

        m_capturing = true;
        m_thread = std::thread(
            [this, display, fps = std::min(maxFps, kMostFps), sink = std::move(sink),
             apart = ApartPointer(m_pointerSink)]() mutable
            {
                capture(display, fps, sink, apart);
            });
        return true;
    }

    bool pointerApart(PointerSink sink) override
    {
        m_pointerSink = std::move(sink);
        return m_pointerSink != nullptr;
    }

    void stopCapture() override
    {
        m_capturing = false;

        if (m_thread.joinable())
        {
            m_thread.join();
        }
    }

    bool inject(const InputEvent& e, std::string* err) override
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

    void releaseAll() override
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

    void onEnded(EndedFn f) override
    {
        const std::lock_guard lock(m_lock);
        m_ended = std::move(f);
    }

private:
    void outWanted()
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

    struct Put
    {
        int display = 0;
        double x = 0, y = 0;
        Clock::time_point at{};
    }; // where input put the pointer last

    // The pointer as it lies on the screen. Which of its pixels points the kernel mostly doesn't say (HotSpot).
    class ApartPointer
    {
    public:
        explicit ApartPointer(PointerSink sink)
            : m_teller(std::move(sink))
        {}

        explicit operator bool() const { return bool(m_teller); }

        void look(const KmsScreen::Pointer& p, const Put& put, int display, int width, int height)
        {
            if (!p.image)
            {
                return m_teller.tell(false, 0, 0, width, height);
            }

            bool news = !same(m_image.get(), *p.image);

            if (news)
            {
                m_image = p.image;
                m_hot.see(*m_image);
            }

            const auto rested =
                Clock::now() - put.at; // it is where it was put: a moment later, and before anybody else moved it
            if (put.display == display && rested > std::chrono::milliseconds(120) &&
                rested < std::chrono::milliseconds(350))
            {
                news = m_hot.put(int(std::lround(put.x * (width - 1))), int(std::lround(put.y * (height - 1))), p.left,
                                 p.top) ||
                       news;
            }

            m_teller.tell(true, p.left + m_hot.x(), p.top + m_hot.y(), width, height,
                          news ? std::make_shared<Pointer::Look>(Pointer::Look
                          {
                              m_image,
                              m_hot.x(),
                              m_hot.y()
                          })
                               : nullptr);
        }

    private:
        PointerTeller m_teller;
        HotSpot m_hot;
        std::shared_ptr<Picture> m_image;
    };

    static constexpr auto kWakesWithin = std::chrono::seconds(6);

    // With m_look held: no monitor shows anything. One that the desktop put to sleep comes back when a mouse moves.
    bool asleep()
    {
        if (!m_screen || !m_screen->displays().empty())
        {
            return false;
        }

        m_waker.nudge();
        return true;
    }

    // A mouse of its own for that: the session's may be missing (only seeing) or be somebody's hand just now.
    class Waker
    {
    public:
        void nudge()
        {
            const std::lock_guard lock(m_lock);
            std::string ignored;

            if (Clock::now() < m_next || !m_mouse.open(&ignored))
            {
                return;
            }

            m_next = Clock::now() + std::chrono::milliseconds(700); // the desktop needs a moment to notice a new mouse
            m_mouse.send(InputEvent::move(0, 0.5, m_there ? 0.5 : 0.501), &ignored);
            m_there = !m_there;
        }

    private:
        std::mutex m_lock;
        UinputDevice m_mouse;
        Clock::time_point m_next{};
        bool m_there = false;
    };

    static constexpr int kMostFps = 30; // each look copies the whole picture
    static constexpr auto kPatience =
        std::chrono::seconds(20); // nothing on the monitor: the display server is starting or the screen sleeps

    // The graphics driver's part belongs to one thread, so this one has a screen of its own.
    void capture(int display, int fps, const FrameSink& sink, ApartPointer& apart)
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

    static bool same(const Picture* a, const Picture& b)
    {
        return a && a->width() == b.width() && a->height() == b.height() && a->stride() == b.stride() &&
               std::equal(a->pixels(), a->pixels() + std::ptrdiff_t(a->stride()) * a->height(), b.pixels());
    }

    Put lastPut()
    {
        const std::lock_guard lock(m_look);
        return m_put;
    }

    std::string m_why;
    Clock::time_point m_since;
    Waker m_waker;
    std::unique_ptr<KmsScreen> m_screen;
    std::mutex m_look; // m_screen, m_sizes and m_put
    std::vector<std::pair<int, int>> m_sizes;
    Put m_put;
    PointerSink m_pointerSink; // the session's thread
    std::mutex m_lock;         // the input, and who hears of the end
    EvdevHold m_hold
    {
        [this]
        {
            outWanted();
        }
    };
    UinputDevice m_input;
    HeldInput m_held;
    EndedFn m_ended;
    SeatState m_seat;
    std::thread m_thread;
    std::atomic<bool> m_open{ false }, m_capturing{ false };
};

} // namespace

std::unique_ptr<Desktop> Backends::unattended()
{
    return std::make_unique<KmsDesktop>();
}

} // namespace updraft::desk
