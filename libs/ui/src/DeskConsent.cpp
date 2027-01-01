#include "updraft/ui/DeskConsent.h"

#include <algorithm>

namespace updraft::ui
{

QString DeskConsent::questionText(const Ask& a)
{
    if (a.microphone)
    {
        return tr("Let them listen to your microphone?");
    }

    return a.macro.isEmpty() ? tr("Share this screen?") : tr("Run the macro “%1”?").arg(a.macro);
}

QString DeskConsent::titleText(const Ask& a)
{
    return a.microphone        ? tr("Use your microphone?")
           : a.macro.isEmpty() ? tr("Share your screen?")
                               : tr("Let a macro run?");
}

// Who asks, no more surely than it is known.
QString DeskConsent::askerText(const Ask& a)
{
    return a.verified ? tr("From %1, whose key was checked").arg(a.name)
                      : tr("From “%1”, which was not checked: allow it only if you expect it").arg(a.name);
}

QStringList DeskConsent::macroPoints(const Ask& a)
{
    return
    {
        tr("Moves the mouse and types: %1, about %2")
            .arg(amount(a.steps, tr("one step"), tr("%1 steps")),
                 amount(a.seconds, tr("one second"), tr("%1 seconds"))),
        a.pausesForYou ? tr("Pauses when you use the mouse or keyboard") : tr("Goes on when you use the mouse"),
        tr("To stop: End in the banner")
    };
}

QStringList DeskConsent::sharePoints(const Ask& a)
{
    QStringList points
    {
        tr("They see everything on it, up to %1").arg(amount(a.minutes, tr("one minute"), tr("%1 minutes")))
    };

    if (a.control)
    {
        points << (a.holds ? tr("They can use the mouse and keyboard, and lock yours")
                           : tr("They can use the mouse and keyboard"));
    }

    if (a.sound)
    {
        points << tr("They can hear what it plays, and talk from its speakers");
    }

    points << (a.holds ? tr("To stop: End in the banner, or Esc three times") : tr("To stop: End in the banner"));
    return points;
}

QStringList DeskConsent::allPoints(const Ask& a)
{
    const bool macro = !a.macro.isEmpty();
    QStringList points{ askerText(a) };

    if (a.microphone)
    {
        points << tr("They hear what is said near this computer") << tr("To stop: Turn off microphone in the banner");
        return points;
    }

    points << (macro ? macroPoints(a) : sharePoints(a));

    if (a.desktopAsksToo)
    {
        points
            << (a.control || macro
                    ? tr("Your desktop asks next: choose the screen and allow control (GNOME: “Allow Remote Interaction”)")
                    : tr("Your desktop asks next: choose the screen"));
    }

    return points;
}

DeskConsent::DeskConsent(const Ask& ask, int answerSeconds, QObject* parent)
    : Notice(parent),
      m_title(titleText(ask)),
      m_microphone(ask.microphone),
      m_question(questionText(ask)),
      m_points(allPoints(ask)),
      m_left(answerSeconds),
      m_mayNarrow((ask.control || ask.sound) && ask.macro.isEmpty() && !ask.microphone)
{
    make("DeskConsentView", "notice");
    window()->setProperty("_q_showWithoutActivating", false); // it waits for an answer

    const auto onTimeout = [this]
    {
        --m_left;
        emit counted();

        if (m_left <= 0)
        {
            deny();
        }
    };

    connect(&m_timer, &QTimer::timeout, this, onTimeout);
    m_timer.start(1000);
}

QString DeskConsent::countdown() const
{
    return tr("Denied in %1").arg(amount(std::max(0, m_left), tr("one second"), tr("%1 seconds")));
}

void DeskConsent::end(bool allowed)
{
    if (m_ended)
    {
        return;
    }

    m_ended = true;
    m_allowed = allowed;
    m_timer.stop();
    window()->hide();
    emit finished(allowed);
}

} // namespace updraft::ui
