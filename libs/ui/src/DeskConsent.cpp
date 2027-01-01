#include "updraft/ui/DeskConsent.h"

#include <algorithm>

namespace updraft::ui
{

QString DeskConsent::questionText(const Ask& a)
{
    if (!a.macro.isEmpty())
    {
        return tr("Let the macro “%1” run on this computer?").arg(a.macro);
    }

    return a.control ? tr("Let someone see this screen, and control it when they want to?")
                     : tr("Let someone see this screen?");
}

// Who asks, no more surely than it is known.
QString DeskConsent::askerText(const Ask& a)
{
    if (a.verified)
    {
        return tr("Asked by %1. This computer checked their signature.").arg(a.name);
    }

    return tr("Asked by a program running under your account, which gives the name “%1”. It may be your fleet's agent, but that cannot be verified: "
              "allow it only if you expect it.")
        .arg(a.name);
}

QString DeskConsent::detailText(const Ask& a)
{
    QStringList lines{ askerText(a) };

    if (!a.macro.isEmpty())
    {
        lines << tr("It moves the mouse and types by itself: %1, about %2.")
                     .arg(amount(a.steps, tr("one step"), tr("%1 steps")),
                          amount(a.seconds, tr("one second"), tr("%1 seconds")));
        lines << (a.pausesForYou ? tr("It pauses when you use the mouse or keyboard.")
                                 : tr("Using your mouse does not pause it here: press End in the banner to stop it."));
    }
    else
    {
        lines << tr("They see everything on it, for up to %1.")
                     .arg(amount(a.minutes, tr("one minute"), tr("%1 minutes")));

        if (a.control)
        {
            lines << (a.holds
                          ? tr("When they take control they move the mouse and type. Yours may be locked meanwhile.")
                          : tr("When they take control they move the mouse and type."));
        }

        lines << (a.holds ? tr("A banner stays on screen all the time. Press End in it, or Esc three times, to stop.")
                          : tr("A banner stays on screen all the time. Press End in it to stop."));
    }

    if (a.desktopAsksToo)
    {
        lines
            << (a.control || !a.macro.isEmpty()
                    ? tr("Your desktop may ask as well: choose the screen, and allow control there (on GNOME: “Allow Remote Interaction”).")
                    : tr("Your desktop will ask as well, and lets you choose the screen."));
    }

    return lines.join(QLatin1Char('\n'));
}

DeskConsent::DeskConsent(const Ask& ask, int answerSeconds, QObject* parent)
    : Notice(parent),
      m_title(ask.macro.isEmpty() ? tr("Share your screen?") : tr("Let a macro run?")),
      m_question(questionText(ask)),
      m_details(detailText(ask)),
      m_left(answerSeconds),
      m_mayNarrow(ask.control && ask.macro.isEmpty())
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
    return tr("Denied automatically in %1").arg(amount(std::max(0, m_left), tr("one second"), tr("%1 seconds")));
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
