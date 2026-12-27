#include "updraft/desk/Desktop.h"

#include <algorithm>

namespace updraft::desk
{

Rect Rect::clipped(int w, int h) const
{
    const int left = std::clamp(x, 0, w), top = std::clamp(y, 0, h);
    const int right = int(std::clamp<std::int64_t>(std::int64_t(x) + width, 0, w)),
              bottom = int(std::clamp<std::int64_t>(std::int64_t(y) + height, 0, h));
    return { left, top, right - left, bottom - top };
}

// Bilinear, in 1/256 steps: enough for a picture made smaller by a quarter or a half.
std::shared_ptr<Picture> Picture::scaled(const Image& from, int width, int height)
{
    auto out = std::make_shared<Picture>(width, height);
    const std::uint8_t* src = from.pixels();

    if (!src)
    {
        return nullptr;
    }

    struct Column
    {
        int at, next;
        std::uint32_t part;
    };

    std::vector<Column> columns(static_cast<std::size_t>(width));
    const auto map = [](int i, int n, int m)
    {
        // where output pixel i of n falls among m
        const std::int64_t p = std::max<std::int64_t>(0, (std::int64_t(2 * i + 1) * m * 256 / (2 * n)) - 128);
        const int at = std::min(int(p >> 8), m - 1);
        return Column
        {
            at,
            std::min(at + 1, m - 1),
            std::uint32_t(p & 255)
        };
    };

    for (int x = 0; x < width; ++x)
    {
        columns[std::size_t(x)] = map(x, width, from.width());
    }

    for (int y = 0; y < height; ++y)
    {
        const Column r = map(y, height, from.height());
        const std::uint8_t *a = src + std::ptrdiff_t(r.at) * from.stride(),
                           *b = src + std::ptrdiff_t(r.next) * from.stride();
        std::uint8_t* to = out->data() + std::ptrdiff_t(y) * out->stride();
        for (const Column& c : columns)
        {
            for (int k = 0; k < 4; ++k)
            {
                const std::uint32_t top = a[c.at * 4 + k] * (256 - c.part) + a[c.next * 4 + k] * c.part;
                const std::uint32_t low = b[c.at * 4 + k] * (256 - c.part) + b[c.next * 4 + k] * c.part;
                *to++ = std::uint8_t((top * (256 - r.part) + low * r.part) >> 16);
            }
        }
    }

    return out;
}

InputEvent InputEvent::move(int display, double x, double y)
{
    InputEvent e;
    e.display = display;
    e.x = x;
    e.y = y;
    return e;
}

InputEvent InputEvent::press(MouseButton b, bool down)
{
    InputEvent e;
    e.kind = Kind::Button;
    e.button = b;
    e.down = down;
    return e;
}

InputEvent InputEvent::key(std::uint16_t usage, bool down)
{
    InputEvent e;
    e.kind = Kind::Key;
    e.usage = usage;
    e.down = down;
    return e;
}

InputEvent InputEvent::scroll(double dx, double dy)
{
    InputEvent e;
    e.kind = Kind::Scroll;
    e.dx = dx;
    e.dy = dy;
    return e;
}

InputEvent InputEvent::type(std::string utf8)
{
    InputEvent e;
    e.kind = Kind::Text;
    e.text = std::move(utf8);
    return e;
}

std::string SessionStates::name(SessionState s)
{
    switch (s)
    {
    case SessionState::Active:
        return "active";
    case SessionState::Secure:
        return "secure";
    case SessionState::Locked:
        return "locked";
    case SessionState::NoUser:
        return "no-user";
    case SessionState::Unknown:
        return "unknown";
    }

    return "unknown";
}

void HeldInput::note(const InputEvent& e)
{
    if (e.kind != InputEvent::Kind::Key && e.kind != InputEvent::Kind::Button)
    {
        return;
    }

    std::erase_if(m_held,
                  [&](const InputEvent& h)
                  {
                      return h.kind == e.kind && h.usage == e.usage && h.button == e.button;
                  });

    if (e.down)
    {
        m_held.push_back(e);
    }
}

void HeldInput::release(const std::function<bool(const InputEvent&)>& send)
{
    std::vector<InputEvent> kept;

    for (InputEvent& up : takeReleases())
    {
        if (send(up))
        {
            continue;
        }

        up.down = true;
        kept.insert(kept.begin(), up);
    }

    m_held = std::move(kept);
}

std::vector<InputEvent> HeldInput::takeReleases()
{
    std::vector<InputEvent> out(m_held.rbegin(), m_held.rend());

    for (InputEvent& e : out)
    {
        e.down = false;
    }

    m_held.clear();
    return out;
}

} // namespace updraft::desk
