#include "updraft/desk/MacroPlayer.h"

#include "updraft/desk/MacroTimeline.h"

#include <algorithm>

namespace updraft::desk
{

using fleet::Macro;
using fleet::MacroStep;
using Kind = MacroStep::Kind;
using std::chrono::milliseconds;

MacroPlayer::Progress MacroPlayer::play(const Macro& macro)
{
    const int perPass = int(macro.steps.size());

    m_state = {};
    m_state.running = true;
    m_state.of = perPass * macro.repeat;
    m_base = Clock::now();

    if (m_longest.count() > 0)
    {
        m_until = m_base + m_longest;
    }

    m_ignoreBefore = m_base + milliseconds(300); // the click that allowed it
    report();

    std::optional<MacroTimeline::Point> from;
    milliseconds passLength{ 0 };

    for (const MacroStep& step : macro.steps)
    {
        passLength += milliseconds(step.durationMs());
    }

    for (int pass = 0; pass < macro.repeat; ++pass)
    {
        const bool isDone = playEntries(MacroTimeline::expand(macro, from), pass * perPass) &&
                            waitUntil(m_base + passLength); // the last wait
        if (!isDone)
        {
            break;
        }

        m_state.steps = (pass + 1) * perPass;
        m_base += passLength;
        from = MacroTimeline::endsAt(macro);
        report();
    }

    m_desktop.releaseAll();
    m_down.clear();

    const Lock lock(m_lock);

    m_state.running = m_state.paused = false;
    m_state.reason = m_reason.empty() ? "done" : m_reason;
    return m_state;
}

bool MacroPlayer::playEntries(const std::vector<MacroTimeline::Entry>& entries, int stepsBefore)
{
    for (const MacroTimeline::Entry& entry : entries)
    {
        m_state.steps = stepsBefore + entry.step;

        // a pause moves m_base, so it is looked at for each
        if (!waitUntil(m_base + milliseconds(entry.atMs)) || !send(entry))
        {
            return false;
        }
    }

    return true;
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

    const InputEvent& event = e.event;

    if (event.kind == InputEvent::Kind::Text)
    {
        ++m_state.characters;
    }

    if (event.kind == InputEvent::Kind::Key && event.down)
    {
        ++m_state.keys;
    }

    if (event.kind == InputEvent::Kind::Button && event.down)
    {
        ++m_state.clicks;
    }

    if (event.kind != InputEvent::Kind::Key && event.kind != InputEvent::Kind::Button)
    {
        return true;
    }

    if (event.down)
    {
        m_down.push_back(event);
    }
    else
    {
        const auto matches = [&](const InputEvent& d)
        {
            return d.kind == event.kind && d.usage == event.usage && d.button == event.button;
        };

        std::erase_if(m_down, matches);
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
        const bool interrupted = personIsActive();
        const auto pausedAt = Clock::now();

        if (interrupted && !pause())
        {
            return false;
        }

        if (interrupted)
        {
            const auto waited = Clock::now() - pausedAt;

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

        const auto hasEnded = [this]
        {
            return !m_reason.empty();
        };

        m_wake.wait_until(lock, std::min(due, now + milliseconds(40)), hasEnded);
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

        const auto mayGoOnNow = [this]
        {
            return m_resume || !m_reason.empty();
        };

        const bool answered = m_wake.wait_until(lock, std::min(limit, m_until), mayGoOnNow);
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

} // namespace updraft::desk
