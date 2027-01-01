#include "updraft/desk/MacroRun.h"

#include "updraft/desk/MacroPlayer.h"

#include <algorithm>

namespace updraft::desk
{

using fleet::Macro;
using std::chrono::milliseconds;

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

    m_thread.wait();
}

void MacroRun::start()
{
    m_started = Clock::now();

    const auto work = [this]
    {
        run();
    };

    m_thread.start(work);
}

void MacroRun::end(const std::string& reason)
{
    m_player.stop(reason);
    m_desktop.interrupt();
}

void MacroRun::run()
{
    MacroPlayer::Progress progress;
    progress.of = int(m_macro.steps.size()) * m_macro.repeat;

    std::string why;
    if (!m_desktop.open(Scope::Control, &why))
    {
        progress.reason = m_desktop.refusal();
    }
    else if (const std::string refusal = m_desktop.controlRefusal(); !refusal.empty())
    {
        progress.reason = refusal == "control-unsupported" ? "unsupported" : refusal;
    }
    else if (std::size_t(m_macro.display) >= m_desktop.displays().size())
    {
        progress.reason = "unsupported";
    }
    else
    {
        const auto onEnded = [this](const std::string& reason)
        {
            m_player.stop(reason);
        };

        m_desktop.onEnded(onEnded);

        const auto left = m_longest - std::chrono::duration_cast<milliseconds>(Clock::now() - m_started);

        m_player.setLimit(std::max(left, milliseconds(1)));
        progress = m_player.play(m_macro);
        m_desktop.onEnded({});
    }

    m_desktop.close();

    if (m_ended)
    {
        m_ended(progress);
    }
}

} // namespace updraft::desk
