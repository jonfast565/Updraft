#include "updraft/desk/MacroPlayer.h"

#include <algorithm>
#include <set>

namespace updraft::desk
{

using fleet::Keys;
using fleet::Macro;
using fleet::MacroStep;
using Kind = MacroStep::Kind;
using std::chrono::milliseconds;

namespace
{

// Turns steps into entries, one after another.
class Expander
{
public:
    explicit Expander(std::optional<MacroTimeline::Point> from)
        : m_at(from)
    {}

    void step(const Macro& m, const MacroStep& s, int index)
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

    std::vector<MacroTimeline::Entry> take() { return std::move(m_out); }

private:
    void add(int after, InputEvent e) { m_out.push_back({ m_now + after, m_step, std::move(e) }); }

    void glide(std::optional<MacroTimeline::Point> from, MacroTimeline::Point to, int start, int ms)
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

    void click(const MacroStep& s)
    {
        for (int i = 0; i < s.count; ++i)
        {
            const int at = i * (Macro::kHoldMs + Macro::kGapMs);
            add(at, InputEvent::press(s.button, true));
            add(at + Macro::kHoldMs, InputEvent::press(s.button, false));
        }
    }

    void drag(const MacroStep& s)
    {
        const int hold = Macro::kDragHoldMs;
        add(0, InputEvent::move(m_display, s.x, s.y));
        add(hold / 2, InputEvent::press(MouseButton::Left, true));
        glide(MacroTimeline::Point
        {
            s.x,
            s.y
        }, { s.toX, s.toY }, hold, s.ms);
        add(hold + s.ms + hold / 2, InputEvent::press(MouseButton::Left, false));
    }

    // A modifier an earlier press step holds stays down: the combination neither presses nor releases it.
    void combo(const fleet::KeyCombo& c)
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

        add(Macro::kKeyMs / 4, InputEvent::key(c.key, true));
        add(Macro::kKeyMs / 2, InputEvent::key(c.key, false));

        for (auto m = mine.rbegin(); m != mine.rend(); ++m)
        {
            add(Macro::kKeyMs * 3 / 4, InputEvent::key(*m, false));
        }
    }

    void type(const std::string& text)
    {
        int at = 0;
        for (std::size_t i = 0; i < text.size(); at += Macro::kCharMs)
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

            const std::uint16_t key = *Keys::usage(one == "\n" ? "enter" : "tab");
            add(at, InputEvent::key(key, true));
            add(at + Macro::kCharMs / 2, InputEvent::key(key, false));
        }
    }

    std::optional<MacroTimeline::Point> m_at;
    int m_now = 0, m_step = 0, m_display = 0;
    std::set<std::uint16_t> m_held;
    std::vector<MacroTimeline::Entry> m_out;
};

} // namespace

std::vector<MacroTimeline::Entry> MacroTimeline::expand(const Macro& m, std::optional<Point> from)
{
    Expander x(from);

    for (std::size_t i = 0; i < m.steps.size(); ++i)
    {
        x.step(m, m.steps[i], int(i));
    }

    return x.take();
}

std::optional<MacroTimeline::Point> MacroTimeline::endsAt(const Macro& m)
{
    for (auto s = m.steps.rbegin(); s != m.steps.rend(); ++s)
    {
        if (s->kind == Kind::Move)
        {
            return Point
            {
                s->x,
                s->y
            };
        }

        if (s->kind == Kind::Drag)
        {
            return Point
            {
                s->toX,
                s->toY
            };
        }
    }

    return std::nullopt;
}

MacroPlayer::Progress MacroPlayer::play(const Macro& m)
{
    const int perPass = int(m.steps.size());
    m_state = {};
    m_state.running = true;
    m_state.of = perPass * m.repeat;
    m_base = Clock::now();

    if (m_longest.count() > 0)
    {
        m_until = m_base + m_longest;
    }

    m_ignoreBefore = m_base + milliseconds(300); // the click that allowed it
    report();
    std::optional<MacroTimeline::Point> from;
    std::int64_t passMs = 0;

    for (const MacroStep& s : m.steps)
    {
        passMs += s.durationMs();
    }

    for (int pass = 0; pass < m.repeat; ++pass)
    {
        bool on = true;

        for (const MacroTimeline::Entry& e : MacroTimeline::expand(m, from))
        {
            m_state.steps = pass * perPass + e.step;
            on = waitUntil(m_base + milliseconds(e.atMs)) && send(e);

            if (!on)
            {
                break;
            }
        }

        on = on && waitUntil(m_base + milliseconds(passMs)); // the last wait

        if (!on)
        {
            break;
        }

        m_state.steps = (pass + 1) * perPass;
        m_base += milliseconds(passMs);
        from = MacroTimeline::endsAt(m);
        report();
    }

    m_desktop.releaseAll();
    m_down.clear();
    const Lock lock(m_lock);
    m_state.running = m_state.paused = false;
    m_state.reason = m_reason.empty() ? "done" : m_reason;
    return m_state;
}

bool MacroPlayer::mayGoOn()
{
    if (Clock::now() >= m_until)
    {
        end("expired");
    }
    else if (m_desktop.sessionState() != SessionState::Active)
    {
        end("locked");
    }

    const Lock lock(m_lock);
    return m_reason.empty();
}

bool MacroPlayer::send(const MacroTimeline::Entry& e)
{
    if (!mayGoOn())
    {
        return false; // right before each piece of input
    }

    std::string why;
    if (!m_desktop.inject(e.event, &why))
    {
        end("input");
        return false;
    }

    const InputEvent& i = e.event;

    if (i.kind == InputEvent::Kind::Text)
    {
        ++m_state.characters;
    }

    if (i.kind == InputEvent::Kind::Key && i.down)
    {
        ++m_state.keys;
    }

    if (i.kind == InputEvent::Kind::Button && i.down)
    {
        ++m_state.clicks;
    }

    if (i.kind != InputEvent::Kind::Key && i.kind != InputEvent::Kind::Button)
    {
        return true;
    }

    if (i.down)
    {
        m_down.push_back(i);
    }
    else
    {
        std::erase_if(m_down,
                      [&](const InputEvent& d)
                      {
                          return d.kind == i.kind && d.usage == i.usage && d.button == i.button;
                      });
    }

    return true;
}

// Waits in short pieces, so a stop, the person's own input and a locked screen are seen soon.
bool MacroPlayer::waitUntil(Clock::time_point due)
{
    for (;;)
    {
        if (!mayGoOn())
        {
            return false;
        }

        const auto now = Clock::now();

        if (personIsActive())
        {
            const auto before = Clock::now();

            if (!pause())
            {
                return false;
            }

            const auto waited = Clock::now() - before;
            m_base += waited;
            due += waited;
            continue;
        }

        Lock lock(m_lock);

        if (!m_reason.empty())
        {
            return false;
        }

        if (now >= due)
        {
            return true;
        }

        m_wake.wait_until(lock, std::min(due, now + milliseconds(40)),
                          [this]
                          {
                              return !m_reason.empty();
                          });
    }
}

bool MacroPlayer::personIsActive()
{
    return m_desktop.lastLocalInput() > m_ignoreBefore;
}

bool MacroPlayer::pause()
{
    m_desktop.releaseAll();
    m_state.paused = true;
    report();

    {
        Lock lock(m_lock);
        m_resume = false;

        const auto limit = Clock::now() + m_pauseLimit;
        const bool answered = m_wake.wait_until(lock, std::min(limit, m_until),
                                                [this]
                                                {
                                                    return m_resume || !m_reason.empty();
                                                });
        if (!answered)
        {
            m_reason = limit <= m_until ? "interrupted" : "expired";
        }

        if (!m_reason.empty())
        {
            return false;
        }
    }

    m_state.paused = false;
    m_ignoreBefore = Clock::now() + milliseconds(300); // the click on Continue
    report();

    std::string why;
    for (const InputEvent& e : m_down)
    {
        if (!m_desktop.inject(e, &why))
        {
            end("input");
            return false;
        }
    }

    return true;
}

void MacroPlayer::end(std::string reason)
{
    const Lock lock(m_lock);

    if (m_reason.empty())
    {
        m_reason = std::move(reason);
    }
}

void MacroPlayer::stop(std::string reason)
{
    end(std::move(reason));
    m_wake.notify_all();
}

void MacroPlayer::resume()
{
    {
        const Lock lock(m_lock);
        m_resume = true;
    }

    m_wake.notify_all();
}

void MacroPlayer::report()
{
    if (m_progress)
    {
        m_progress(m_state);
    }
}

MacroRun::MacroRun(Desktop& desktop, Macro macro, milliseconds longest, MacroPlayer::ProgressFn progress,
                   std::function<void(const MacroPlayer::Progress&)> ended)
    : m_desktop(desktop),
      m_macro(std::move(macro)),
      m_ended(std::move(ended)),
      m_player(desktop, std::move(progress)),
      m_longest(longest)
{}

MacroRun::~MacroRun()
{
    end("ended-here");

    if (m_thread.joinable())
    {
        m_thread.join();
    }
}

void MacroRun::start()
{
    m_started = Clock::now();
    m_thread = std::thread(
        [this]
        {
            run();
        });
}

void MacroRun::end(const std::string& reason)
{
    m_player.stop(reason);
    m_desktop.interrupt();
}

void MacroRun::run()
{
    MacroPlayer::Progress r;
    r.of = int(m_macro.steps.size()) * m_macro.repeat;

    std::string why;
    if (!m_desktop.open(Scope::Control, &why))
    {
        r.reason = m_desktop.refusal();
    }
    else if (std::size_t(m_macro.display) >= m_desktop.displays().size())
    {
        r.reason = "unsupported";
    }
    else
    {
        m_desktop.onEnded(
            [this](const std::string& reason)
            {
                m_player.stop(reason);
            });
        const auto left = m_longest - std::chrono::duration_cast<milliseconds>(Clock::now() - m_started);
        m_player.setLimit(std::max(left, milliseconds(1)));
        r = m_player.play(m_macro);
        m_desktop.onEnded({});
    }

    m_desktop.close();

    if (m_ended)
    {
        m_ended(r);
    }
}

} // namespace updraft::desk
