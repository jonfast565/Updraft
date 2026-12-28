#include "Expander.h"

#include "updraft/desk/MacroTimeline.h"
#include "updraft/fleet/Keys.h"

namespace updraft::desk
{

void Expander::step(const fleet::Macro& m, const fleet::MacroStep& s, int index)
{
    m_display = m.display;
    m_step = index;

    switch (s.kind)
    {
    case Kind::Move:
        glide(m_at, { s.x, s.y }, 0, s.ms);
        break;
    case Kind::Click:
        click(s);
        break;
    case Kind::Wait:
        break;
    case Kind::Key:
        combo(s.keys);
        break;
    case Kind::Text:
        type(s.text);
        break;
    case Kind::Press:
        m_held.insert(s.keys.key);
        add(0, InputEvent::key(s.keys.key, true));
        break;
    case Kind::Release:
        m_held.erase(s.keys.key);
        add(0, InputEvent::key(s.keys.key, false));
        break;
    case Kind::Scroll:
        add(0, InputEvent::scroll(s.dx, s.dy));
        break;
    case Kind::Drag:
        drag(s);
        break;
    }

    m_now += s.durationMs();
}

void Expander::glide(std::optional<MacroTimeline::Point> from, MacroTimeline::Point to, int start, int ms)
{
    for (int t = MacroTimeline::kMoveEveryMs; from && t < ms; t += MacroTimeline::kMoveEveryMs)
    {
        const double part = double(t) / ms;

        add(start + t, InputEvent::move(m_display, from->first + (to.first - from->first) * part,
                                        from->second + (to.second - from->second) * part));
    }

    add(start + ms, InputEvent::move(m_display, to.first, to.second));
    m_at = to;
}

void Expander::click(const fleet::MacroStep& s)
{
    for (int i = 0; i < s.count; ++i)
    {
        const int at = i * (fleet::Macro::kHoldMs + fleet::Macro::kGapMs);

        add(at, InputEvent::press(s.button, true));
        add(at + fleet::Macro::kHoldMs, InputEvent::press(s.button, false));
    }
}

void Expander::drag(const fleet::MacroStep& s)
{
    const int hold = fleet::Macro::kDragHoldMs;

    add(0, InputEvent::move(m_display, s.x, s.y));
    add(hold / 2, InputEvent::press(MouseButton::Left, true));
    glide(MacroTimeline::Point
    {
        s.x,
        s.y
    }, { s.toX, s.toY }, hold, s.ms);
    add(hold + s.ms + hold / 2, InputEvent::press(MouseButton::Left, false));
}

void Expander::combo(const fleet::KeyCombo& c)
{
    std::vector<std::uint16_t> mine;

    for (const std::uint16_t m : c.modifiers)
    {
        if (!m_held.contains(m))
        {
            mine.push_back(m);
        }
    }

    for (const std::uint16_t m : mine)
    {
        add(0, InputEvent::key(m, true));
    }

    add(fleet::Macro::kKeyMs / 4, InputEvent::key(c.key, true));
    add(fleet::Macro::kKeyMs / 2, InputEvent::key(c.key, false));

    for (auto m = mine.rbegin(); m != mine.rend(); ++m)
    {
        add(fleet::Macro::kKeyMs * 3 / 4, InputEvent::key(*m, false));
    }
}

void Expander::type(const std::string& text)
{
    int at = 0;
    for (std::size_t i = 0; i < text.size(); at += fleet::Macro::kCharMs)
    {
        std::size_t n = 1;

        while (i + n < text.size() && (static_cast<unsigned char>(text[i + n]) & 0xC0) == 0x80)
        {
            ++n;
        }

        const std::string one = text.substr(i, n);

        i += n;

        if (one != "\n" && one != "\t")
        {
            add(at, InputEvent::type(one));
            continue;
        }

        const std::uint16_t key = *fleet::Keys::usage(one == "\n" ? "enter" : "tab");

        add(at, InputEvent::key(key, true));
        add(at + fleet::Macro::kCharMs / 2, InputEvent::key(key, false));
    }
}

} // namespace updraft::desk
