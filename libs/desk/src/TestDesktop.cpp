#include "updraft/desk/TestDesktop.h"

#include "Arrow.h"
#include "Page.h"
#include "Parts.h"
#include "TestPaint.h"
#include "updraft/desk/Pixels.h"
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
    const Permissions currentPermissions = permissions();
    const std::string& why = scope == Scope::Control && currentPermissions.view.empty() ? currentPermissions.control
                                                                                        : currentPermissions.view;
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

    auto work = [this, display, fps = std::min(maxFps, m_opt.fps), sink = std::move(sink)]
    {
        draw(display, fps, sink);
    };

    m_thread = std::thread(std::move(work));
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

        Frame frame;
        frame.image = images[std::size_t(n) % images.size()];
        frame.captured = Clock::now();

        // the cycle's seam changes everything the moving parts ever cover
        if (n > 0 && n % kCycle != 0)
        {
            frame.dirty = changed(m_opt.width, m_opt.height, int(n % kCycle));
        }

        sink(std::move(frame));
    }
}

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

        Frame frame;
        frame.dirty = act(&page, n, fps);
        const Rect at = pointerPlace(arrow.width, arrow.height);
        const bool moved = !apart && (at.x != shown.x || at.y != shown.y);

        if (n > 0 && frame.dirty.empty() && !moved)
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
            frame.dirty.clear();
        }
        else if (moved)
        {
            frame.dirty.insert(frame.dirty.end(), { shown, at });
        }

        shown = at;
        frame.image = std::move(picture);
        frame.captured = Clock::now();
        sink(std::move(frame));
    }
}

std::vector<Rect> TestDesktop::act(Page* page, std::int64_t n, int fps) const
{
    const auto every = [&](int times)
    {
        return n > 0 && n % std::max(1, fps / times) == 0;
    }; // a second

    if (m_opt.scene == Scene::Typing && every(8))
    {
        return page->typeLetter(int(n));
    }

    if (m_opt.scene == Scene::Scrolling && every(20))
    {
        return page->scroll(3);
    }

    if (m_opt.scene == Scene::Windows && every(1))
    {
        return page->otherWindow(n / fps % 2);
    }

    return {};
}

Rect TestDesktop::pointerPlace(int width, int height)
{
    if (!m_opt.pointer)
    {
        return {};
    }

    const std::lock_guard lock(m_lock);

    if (!m_pointer.visible)
    {
        return {};
    }

    return { int(m_pointer.x * (m_opt.width - 1)), int(m_pointer.y * (m_opt.height - 1)), width, height };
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

    drawGround(out.get(), display);

    const Rect text = parts.text();

    TestPaint::fill(*out, text, 0xFFF7F7F5u);

    for (int line = 0; line * 18 < text.height; ++line)
    {
        // scrolls a line a frame
        writeLine(out.get(), { text.x, text.y + line * 18, text.width, 18 }, std::uint32_t(line + frame) * 2654435761u);
    }

    const Rect win = parts.window(frame);

    TestPaint::fill(*out, win, 0xFFE9EDF2u);
    TestPaint::fill(*out, Rect{ win.x, win.y, win.width, 28 }, 0xFF2563EBu);
    TestPaint::fill(*out, Rect{ win.x + 20, win.y + 50, (win.width - 40) * (frame + 1) / 24, 16 }, 0xFF16A34Au);
    TestPaint::fill(*out, parts.clock(), (frame & 1) ? 0xFFFFFFFFu : 0xFFFFD166u);
    return out;
}

void TestDesktop::drawGround(Picture* onto, int display)
{
    const int width = onto->width();
    const int height = onto->height();
    for (int y = 0; y < height; ++y)
    {
        auto* row = reinterpret_cast<std::uint32_t*>(onto->data() + std::ptrdiff_t(y) * onto->stride());
        const std::uint32_t shade = std::uint32_t(40 + y * 80 / height);
        for (int x = 0; x < width; ++x)
        {
            row[x] = 0xFF000000u | (shade << 16) | ((shade + std::uint32_t(x * 60 / width)) << 8) |
                     std::uint32_t(120 + display * 60);
        }
    }
}

void TestDesktop::writeLine(Picture* onto, const Rect& line, std::uint32_t seed)
{
    for (int x = 12; x + 10 < line.width; x += 9)
    {
        seed = seed * 1664525u + 1013904223u;

        if ((seed >> 28) < 4)
        {
            continue; // a space
        }

        writeLetter(onto, line.x + x, line.y + 3, seed);
    }
}

void TestDesktop::writeLetter(Picture* onto, int x, int y, std::uint32_t seed)
{
    for (int dy = 0; dy < 11; dy += 2)
    {
        if ((seed >> dy) & 1)
        {
            TestPaint::fill(*onto, Rect{ x, y + dy, int(2 + ((seed >> 20) & 5)), 2 }, 0xFF202428u);
        }
    }
}

std::vector<Rect> TestDesktop::changed(int width, int height, int frame)
{
    const Parts parts
    {
        width,
        height
    };

    const Rect rect = parts.window(frame - 1);
    const Rect window = parts.window(frame);
    return
    {
        { rect.x, rect.y, window.x + window.width - rect.x, window.y + window.height - rect.y },
        parts.text(),
        parts.clock()
    };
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

    const auto version = [this](const InputEvent& e)
    {
        if (m_keepsKeys)
        {
            return false;
        }

        m_injected.push_back({ e, Clock::now() });
        return true;
    };

    m_held.release(version);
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
    const auto key = m_hold.key(usage, usage == 0x29, down);

    if (key == LocalHold::Answer::Out)
    {
        endFromSystem("ended-here");
    }

    if (key == LocalHold::Answer::Passes)
    {
        m_localInput = Clock::now();
    }

    return key == LocalHold::Answer::Passes;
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
