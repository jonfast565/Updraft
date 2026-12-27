#include "updraft/desk/TestDesktop.h"

#include "updraft/desk/PointerPack.h"

#include <algorithm>
#include <cstring>

namespace updraft::desk
{

TestDesktop::TestDesktop()
    : TestDesktop(Options{})
{}

TestDesktop::TestDesktop(Options o)
    : m_opt(o)
{
    m_permissions.localInput = true;
}

TestDesktop::~TestDesktop()
{
    close();
}

Permissions TestDesktop::permissions()
{
    const std::lock_guard lock(m_lock);
    return m_permissions;
}

void TestDesktop::setPermissions(Permissions p)
{
    const std::lock_guard lock(m_lock);
    m_permissions = std::move(p);
}

bool TestDesktop::open(Scope scope, std::string* err)
{
    const Permissions p = permissions();
    const std::string& why = scope == Scope::Control && p.view.empty() ? p.control : p.view;
    if (!why.empty())
    {
        *err = why;
        return false;
    }

    m_open = true;
    return true;
}

void TestDesktop::close()
{
    stopCapture();
    m_hold.set(false);
    releaseAll();
    m_open = false;
}

std::vector<Display> TestDesktop::displays()
{
    std::vector<Display> out;

    for (int i = 0; i < m_opt.displays; ++i)
    {
        out.push_back({ "Test display " + std::to_string(i + 1), m_opt.width, m_opt.height, i == 0 });
    }

    return out;
}

bool TestDesktop::startCapture(int display, int maxFps, FrameSink sink, std::string* err)
{
    stopCapture();

    if (display < 0 || display >= m_opt.displays)
    {
        *err = "no such display";
        return false;
    }

    m_capturing = true;
    m_thread = std::thread(
        [this, display, fps = std::min(maxFps, m_opt.fps), sink = std::move(sink)]
        {
            draw(display, fps, sink);
        });
    return true;
}

void TestDesktop::stopCapture()
{
    m_capturing = false;

    if (m_thread.joinable())
    {
        m_thread.join();
    }
}

// Pictures are drawn ahead into a few images, so drawing is not part of what a measurement sees.
void TestDesktop::draw(int display, int fps, FrameSink sink)
{
    if (m_opt.scene != Scene::Pattern || m_opt.pointer)
    {
        return perform(fps, sink);
    }

    constexpr int kCycle = 24;
    std::vector<std::shared_ptr<Picture>> images;

    for (int i = 0; i < (m_opt.moving ? kCycle : 1) && m_capturing; ++i)
    {
        images.push_back(pattern(m_opt.width, m_opt.height, i, display));
    }

    const auto start = Clock::now();
    for (std::int64_t n = 0; m_capturing; ++n)
    {
        std::this_thread::sleep_until(start + std::chrono::nanoseconds(n * 1'000'000'000 / fps));

        if (!m_capturing)
        {
            return;
        }

        if (n > 0 && !m_opt.moving)
        {
            continue;
        }

        Frame f;
        f.image = images[std::size_t(n) % images.size()];
        f.captured = Clock::now();

        // the cycle's seam changes everything the moving parts ever cover
        if (n > 0 && n % kCycle != 0)
        {
            f.dirty = changed(m_opt.width, m_opt.height, int(n % kCycle));
        }

        sink(std::move(f));
    }
}

namespace
{

// The moving parts: a window crossing the screen, a block of scrolling "text" and a small clock.
struct Parts
{
    int w, h;

    Rect window(int frame) const { return { w / 10 + frame * w / 160, h / 6 + frame * h / 240, w * 2 / 5, h * 2 / 5 }; }

    Rect text() const { return { w * 11 / 20, h / 8, w * 2 / 5, h / 2 }; }

    Rect clock() const { return { w - 200, h - 60, 180, 40 }; }
};

void fill(Picture& p, Rect r, std::uint32_t colour)
{
    r = r.clipped(p.width(), p.height());

    for (int y = r.y; y < r.y + r.height; ++y)
    {
        auto* row = reinterpret_cast<std::uint32_t*>(p.data() + std::ptrdiff_t(y) * p.stride());
        std::fill(row + r.x, row + r.x + r.width, colour);
    }
}

} // namespace

namespace
{

// The pointer everybody knows, 12 by 19.
struct Arrow
{
    static PointerShape shape()
    {
        PointerShape p;
        p.width = 12;
        p.height = 19;

        for (int y = 0; y < p.height; ++y)
        {
            for (int x = 0; x < p.width; ++x)
            {
                p.argb.push_back(x > y || y > 16 || (y > 11 && x > 6) ? 0
                                 : x == 0 || x == y || y == 16        ? 0xFF000000u
                                                                      : 0xFFFFFFFFu);
            }
        }

        return p;
    }
};

// A desk with a window of text on it.
class Page
{
public:
    Page(int width, int height)
        : m_picture(TestDesktop::pattern(width, height, 0, 0)),
          m_text{ width / 12, height / 10, width * 5 / 6, height * 4 / 5 }
    {
        fill(0);
    }

    std::shared_ptr<Picture> picture() const { return std::make_shared<Picture>(*m_picture); }

    std::vector<Rect> typeLetter(int n)
    {
        const int across = m_text.width / 9 - 4, down = m_text.height / kLine - 2;
        const Rect at{ m_text.x + 12 + n % across * 9, m_text.y + (n / across % down) * kLine + 4, 9, 13 };
        letter(at.x, at.y, std::uint32_t(n) * 2654435761u);
        return { at };
    }

    std::vector<Rect> scroll(int lines) { return fill(m_first += lines); }

    std::vector<Rect> otherWindow(bool second) { return fill(second ? 5000 : 0); }

private:
    static constexpr int kLine = 18;

    std::vector<Rect> fill(int first)
    {
        updraft::desk::fill(*m_picture, m_text, 0xFFFBFBFAu);

        for (int line = 0; (line + 1) * kLine < m_text.height; ++line)
        {
            std::uint32_t seed = std::uint32_t(first + line) * 2654435761u + 17;
            const int length = int(seed >> 24) % (m_text.width / 9 - 4);
            for (int i = 0; i < length; ++i)
            {
                seed = seed * 1664525u + 1013904223u;

                if ((seed >> 28) >= 3)
                {
                    letter(m_text.x + 12 + i * 9, m_text.y + line * kLine + 4, seed);
                }
            }
        }

        return { m_text };
    }

    void letter(int x, int y, std::uint32_t seed)
    {
        for (int dy = 0; dy < 11; dy += 2)
        {
            if ((seed >> dy) & 1)
            {
                updraft::desk::fill(*m_picture,
                                    { x + int(seed >> (12 + dy) & 1), y + dy, int(2 + ((seed >> 20) & 5)), 2 },
                                    0xFF202428u);
            }
        }
    }

    std::shared_ptr<Picture> m_picture;
    Rect m_text;
    int m_first = 0;
};

} // namespace

void TestDesktop::perform(int fps, const FrameSink& sink)
{
    Page page(m_opt.width, m_opt.height);
    const PointerShape arrow = Arrow::shape();
    Rect shown{};
    const auto start = Clock::now();
    PointerSink apart;

    {
        const std::lock_guard lock(m_lock);
        apart = m_pointerSink;
    }

    if (apart)
    {
        apart({ true, 0.5, 0.5, PointerPack::look(arrow, 0, 0) });
    }

    for (std::int64_t n = 0; m_capturing; ++n)
    {
        std::this_thread::sleep_until(start + std::chrono::nanoseconds(n * 1'000'000'000 / fps));

        if (!m_capturing)
        {
            return;
        }

        Frame f;
        const auto every = [&](int times)
        {
            return n > 0 && n % std::max(1, fps / times) == 0;
        }; // a second

        if (m_opt.scene == Scene::Typing && every(8))
        {
            f.dirty = page.typeLetter(int(n));
        }

        if (m_opt.scene == Scene::Scrolling && every(20))
        {
            f.dirty = page.scroll(3);
        }

        if (m_opt.scene == Scene::Windows && every(1))
        {
            f.dirty = page.otherWindow(n / fps % 2);
        }

        Rect at{};

        if (m_opt.pointer)
        {
            const std::lock_guard lock(m_lock);

            if (m_pointer.visible)
            {
                at =
                {
                    int(m_pointer.x * (m_opt.width - 1)), int(m_pointer.y * (m_opt.height - 1)), arrow.width,
                    arrow.height
                };
            }
        }

        const bool moved = !apart && (at.x != shown.x || at.y != shown.y);

        if (n > 0 && f.dirty.empty() && !moved)
        {
            continue;
        }

        auto picture = page.picture();

        if (!apart && !at.empty())
        {
            Pixels::drawPointer(picture.get(), arrow, at.x, at.y);
        }

        if (n == 0)
        {
            f.dirty.clear();
        }
        else if (moved)
        {
            f.dirty.insert(f.dirty.end(), { shown, at });
        }

        shown = at;
        f.image = std::move(picture);
        f.captured = Clock::now();
        sink(std::move(f));
    }
}

bool TestDesktop::pointerApart(PointerSink sink)
{
    const std::lock_guard lock(m_lock);

    if (!m_opt.pointer)
    {
        return false;
    }

    m_pointerSink = std::move(sink);
    return m_pointerSink != nullptr;
}

void TestDesktop::movePointer(double x, double y, bool visible)
{
    PointerSink tell;

    {
        const std::lock_guard lock(m_lock);
        m_pointer = { visible, x, y, nullptr };
        tell = m_pointerSink;
    }

    if (tell && m_capturing)
    {
        tell({ visible, x, y, nullptr });
    }
}

std::shared_ptr<Picture> TestDesktop::pattern(int width, int height, int frame, int display)
{
    auto out = std::make_shared<Picture>(width, height);

    const Parts parts
    {
        width,
        height
    };

    for (int y = 0; y < height; ++y)
    {
        auto* row = reinterpret_cast<std::uint32_t*>(out->data() + std::ptrdiff_t(y) * out->stride());
        const std::uint32_t shade = std::uint32_t(40 + y * 80 / height);
        for (int x = 0; x < width; ++x)
        {
            row[x] = 0xFF000000u | (shade << 16) | ((shade + std::uint32_t(x * 60 / width)) << 8) |
                     std::uint32_t(120 + display * 60);
        }
    }

    const Rect text = parts.text();
    fill(*out, text, 0xFFF7F7F5u);

    for (int line = 0; line * 18 < text.height; ++line)
    {
        std::uint32_t seed = std::uint32_t(line + frame) * 2654435761u; // scrolls a line a frame
        for (int x = 12; x + 10 < text.width; x += 9)
        {
            seed = seed * 1664525u + 1013904223u;

            if ((seed >> 28) < 4)
            {
                continue; // a space
            }

            for (int dy = 0; dy < 11; dy += 2)
            {
                if ((seed >> dy) & 1)
                {
                    fill(*out, Rect{ text.x + x, text.y + line * 18 + dy + 3, int(2 + ((seed >> 20) & 5)), 2 },
                         0xFF202428u);
                }
            }
        }
    }

    const Rect win = parts.window(frame);
    fill(*out, win, 0xFFE9EDF2u);
    fill(*out, Rect{ win.x, win.y, win.width, 28 }, 0xFF2563EBu);
    fill(*out, Rect{ win.x + 20, win.y + 50, (win.width - 40) * (frame + 1) / 24, 16 }, 0xFF16A34Au);
    fill(*out, parts.clock(), (frame & 1) ? 0xFFFFFFFFu : 0xFFFFD166u);
    return out;
}

std::vector<Rect> TestDesktop::changed(int width, int height, int frame)
{
    const Parts parts
    {
        width,
        height
    };

    const Rect a = parts.window(frame - 1), b = parts.window(frame);
    return { { a.x, a.y, b.x + b.width - a.x, b.y + b.height - a.y }, parts.text(), parts.clock() };
}

bool TestDesktop::inject(const InputEvent& e, std::string* err)
{
    if (m_refuse)
    {
        *err = "refused by the test";
        return false;
    }

    if (e.kind == InputEvent::Kind::Move && (e.display < 0 || e.display >= m_opt.displays))
    {
        *err = "no such display";
        return false;
    }

    {
        const std::lock_guard lock(m_lock);
        m_held.note(e);
        m_injected.push_back({ e, Clock::now() });
    }

    if (e.kind == InputEvent::Kind::Move && m_opt.pointer)
    {
        movePointer(e.x, e.y);
    }

    return true;
}

void TestDesktop::releaseAll()
{
    const std::lock_guard lock(m_lock);
    m_held.release(
        [this](const InputEvent& e)
        {
            if (m_keepsKeys)
            {
                return false;
            }

            m_injected.push_back({ e, Clock::now() });
            return true;
        });
}

void TestDesktop::onEnded(EndedFn f)
{
    const std::lock_guard lock(m_lock);
    m_ended = std::move(f);
}

LocalInput TestDesktop::holdLocal(bool on)
{
    if (!m_canHold)
    {
        return LocalInput::Cannot;
    }

    m_hold.set(on);
    return m_hold.on() ? LocalInput::Held : LocalInput::Free;
}

bool TestDesktop::useLocally()
{
    if (m_hold.other() != LocalHold::Answer::Passes)
    {
        return false;
    }

    m_localInput = Clock::now();
    return true;
}

bool TestDesktop::pressLocally(std::uint16_t usage, bool down)
{
    const auto a = m_hold.key(usage, usage == 0x29, down);

    if (a == LocalHold::Answer::Out)
    {
        endFromSystem("ended-here");
    }

    if (a == LocalHold::Answer::Passes)
    {
        m_localInput = Clock::now();
    }

    return a == LocalHold::Answer::Passes;
}

void TestDesktop::endFromSystem(const std::string& reason)
{
    EndedFn f;

    {
        const std::lock_guard lock(m_lock);
        f = m_ended;
    }

    if (f)
    {
        f(reason);
    }
}

std::vector<TestDesktop::Injected> TestDesktop::injected() const
{
    const std::lock_guard lock(m_lock);
    return m_injected;
}

bool TestDesktop::holdsNothing() const
{
    const std::lock_guard lock(m_lock);
    return m_held.empty();
}

} // namespace updraft::desk
