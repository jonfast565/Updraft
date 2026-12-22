#include "updraft/desk/TestDesktop.h"

#include <algorithm>
#include <cstring>

namespace updraft::desk {

TestDesktop::TestDesktop() : TestDesktop(Options{}) {}
TestDesktop::TestDesktop(Options o) : m_opt(o) { m_permissions.localInput = true; }
TestDesktop::~TestDesktop() { close(); }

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

bool TestDesktop::open(Scope scope, std::string *err)
{
    const Permissions p = permissions();
    const std::string &why = scope == Scope::Control && p.view.empty() ? p.control : p.view;
    if (!why.empty()) { *err = why; return false; }
    m_open = true;
    return true;
}

void TestDesktop::close()
{
    stopCapture();
    releaseAll();
    m_open = false;
}

std::vector<Display> TestDesktop::displays()
{
    std::vector<Display> out;
    for (int i = 0; i < m_opt.displays; ++i) out.push_back({"Test display " + std::to_string(i + 1), m_opt.width, m_opt.height, i == 0});
    return out;
}

bool TestDesktop::startCapture(int display, int maxFps, FrameSink sink, std::string *err)
{
    stopCapture();
    if (display < 0 || display >= m_opt.displays) { *err = "no such display"; return false; }
    m_capturing = true;
    m_thread = std::thread([this, display, fps = std::min(maxFps, m_opt.fps), sink = std::move(sink)] { draw(display, fps, sink); });
    return true;
}

void TestDesktop::stopCapture()
{
    m_capturing = false;
    if (m_thread.joinable()) m_thread.join();
}

// Pictures are drawn ahead into a few images, so drawing is not part of what a measurement sees.
void TestDesktop::draw(int display, int fps, FrameSink sink)
{
    constexpr int kCycle = 24;
    std::vector<std::shared_ptr<Picture>> images;
    for (int i = 0; i < (m_opt.moving ? kCycle : 1) && m_capturing; ++i) images.push_back(pattern(m_opt.width, m_opt.height, i, display));
    const auto start = Clock::now();
    for (std::int64_t n = 0; m_capturing; ++n) {
        std::this_thread::sleep_until(start + std::chrono::nanoseconds(n * 1'000'000'000 / fps));
        if (!m_capturing) return;
        if (n > 0 && !m_opt.moving) continue;
        Frame f;
        f.image = images[std::size_t(n) % images.size()];
        f.captured = Clock::now();
        // the cycle's seam changes everything the moving parts ever cover
        if (n > 0 && n % kCycle != 0) f.dirty = changed(m_opt.width, m_opt.height, int(n % kCycle));
        sink(std::move(f));
    }
}

namespace {
// The moving parts: a window crossing the screen, a block of scrolling "text" and a small clock.
struct Parts {
    int w, h;
    Rect window(int frame) const { return {w / 10 + frame * w / 160, h / 6 + frame * h / 240, w * 2 / 5, h * 2 / 5}; }
    Rect text() const { return {w * 11 / 20, h / 8, w * 2 / 5, h / 2}; }
    Rect clock() const { return {w - 200, h - 60, 180, 40}; }
};
void fill(Picture &p, Rect r, std::uint32_t colour)
{
    r = r.clipped(p.width(), p.height());
    for (int y = r.y; y < r.y + r.height; ++y) {
        auto *row = reinterpret_cast<std::uint32_t *>(p.data() + std::ptrdiff_t(y) * p.stride());
        std::fill(row + r.x, row + r.x + r.width, colour);
    }
}
} // namespace

std::shared_ptr<Picture> TestDesktop::pattern(int width, int height, int frame, int display)
{
    auto out = std::make_shared<Picture>(width, height);
    const Parts parts{width, height};
    for (int y = 0; y < height; ++y) {
        auto *row = reinterpret_cast<std::uint32_t *>(out->data() + std::ptrdiff_t(y) * out->stride());
        const std::uint32_t shade = std::uint32_t(40 + y * 80 / height);
        for (int x = 0; x < width; ++x) row[x] = 0xFF000000u | (shade << 16) | ((shade + std::uint32_t(x * 60 / width)) << 8) | std::uint32_t(120 + display * 60);
    }
    const Rect text = parts.text();
    fill(*out, text, 0xFFF7F7F5u);
    for (int line = 0; line * 18 < text.height; ++line) {
        std::uint32_t seed = std::uint32_t(line + frame) * 2654435761u;   // scrolls a line a frame
        for (int x = 12; x + 10 < text.width; x += 9) {
            seed = seed * 1664525u + 1013904223u;
            if ((seed >> 28) < 4) continue;   // a space
            for (int dy = 0; dy < 11; dy += 2)
                if ((seed >> dy) & 1) fill(*out, Rect{text.x + x, text.y + line * 18 + dy + 3, int(2 + ((seed >> 20) & 5)), 2}, 0xFF202428u);
        }
    }
    const Rect win = parts.window(frame);
    fill(*out, win, 0xFFE9EDF2u);
    fill(*out, Rect{win.x, win.y, win.width, 28}, 0xFF2563EBu);
    fill(*out, Rect{win.x + 20, win.y + 50, (win.width - 40) * (frame + 1) / 24, 16}, 0xFF16A34Au);
    fill(*out, parts.clock(), (frame & 1) ? 0xFFFFFFFFu : 0xFFFFD166u);
    return out;
}

std::vector<Rect> TestDesktop::changed(int width, int height, int frame)
{
    const Parts parts{width, height};
    const Rect a = parts.window(frame - 1), b = parts.window(frame);
    return {{a.x, a.y, b.x + b.width - a.x, b.y + b.height - a.y}, parts.text(), parts.clock()};
}

bool TestDesktop::inject(const InputEvent &e, std::string *err)
{
    if (m_refuse) { *err = "refused by the test"; return false; }
    if (e.kind == InputEvent::Kind::Move && (e.display < 0 || e.display >= m_opt.displays)) { *err = "no such display"; return false; }
    const std::lock_guard lock(m_lock);
    m_held.note(e);
    m_injected.push_back({e, Clock::now()});
    return true;
}

void TestDesktop::releaseAll()
{
    const std::lock_guard lock(m_lock);
    m_held.release([this](const InputEvent &e) {
        if (m_keepsKeys) return false;
        m_injected.push_back({e, Clock::now()});
        return true;
    });
}

void TestDesktop::onEnded(EndedFn f)
{
    const std::lock_guard lock(m_lock);
    m_ended = std::move(f);
}

void TestDesktop::endFromSystem(const std::string &reason)
{
    EndedFn f;
    {
        const std::lock_guard lock(m_lock);
        f = m_ended;
    }
    if (f) f(reason);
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
