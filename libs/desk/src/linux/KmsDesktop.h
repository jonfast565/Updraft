// +--------------------------------------------------------------------------------------------------+
// | File:        KmsDesktop.h                                                                        |
// | Description: Linux: captures and steers the screen through the kernel's display driver, with no  |
// |              desktop session needed.                                                             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "../HotSpot.h"
#include "../PointerTeller.h"
#include "EvdevHold.h"
#include "KmsScreen.h"
#include "SeatState.h"
#include "UinputDevice.h"
#include "updraft/base/ThreadHandle.h"
#include "updraft/desk/Picture.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <mutex>

namespace updraft::desk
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

    Permissions permissions() override;

    SessionState sessionState() override;

    bool open(Scope scope, std::string* err) override;

    std::string controlRefusal() const override { return m_noInput ? "control-unsupported" : ""; }

    LocalInput holdLocal(bool on) override { return m_hold.hold(on); }

    void close() override;

    std::vector<Display> displays() override;

    // The kernel tells nobody that the picture changed, so it is looked at, and passed on only when it did.
    bool startCapture(int display, int maxFps, FrameSink sink, std::string* err) override;

    bool pointerApart(PointerSink sink) override
    {
        m_pointerSink = std::move(sink);
        return m_pointerSink != nullptr;
    }

    void stopCapture() override
    {
        m_capturing = false;

        m_thread.wait();
    }

    bool inject(const InputEvent& e, std::string* err) override;

    void releaseAll() override;

    void onEnded(EndedFn f) override
    {
        const std::lock_guard lock(m_lock);

        m_ended = std::move(f);
    }

private:
    void outWanted();

    struct Put
    {
        int display = 0;
        double x = 0;
        double y = 0;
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
    bool asleep();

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
    void capture(int display, int fps, const FrameSink& sink, ApartPointer& apart);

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
    base::ThreadHandle m_thread;
    std::atomic<bool> m_open{ false };
    std::atomic<bool> m_noInput{ false }; // of the last open()
    std::atomic<bool> m_capturing{ false };
};

} // namespace updraft::desk
