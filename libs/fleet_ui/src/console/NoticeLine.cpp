#include "NoticeLine.h"

#include "updraft/console_core/ConsoleCore.h"
#include "updraft/console_core/ResultsDesk.h"
#include "updraft/fleet_forms/SessionController.h"
#include "updraft/fleet_ui/ConsoleDesk.h"

namespace updraft::fleet_ui
{

using ui_style::Tone;

NoticeLine::NoticeLine(ConsoleDesk& desk)
    : m_desk(desk),
      m_core(desk.core()),
      m_goodNews(&desk)
{
    m_goodNews.setObjectName(QStringLiteral("goodNews"));
    m_goodNews.setSingleShot(true);
    m_goodNews.setInterval(15000);

    const auto close = [this]
    {
        say({});
    };

    QObject::connect(&m_goodNews, &QTimer::timeout, &m_desk, close);
}

void NoticeLine::say(const Message& m)
{
    // What was still on its way when the session ended fails as well: that must not take the button to sign in away.
    if (m_core->session()->ended() && m_message.about == About::Session && m.about != About::Session &&
        !m.text.isEmpty())
    {
        return;
    }

    m_message = m.text.isEmpty() ? Message() : m;

    if (m_message.tone == Tone::Success)
    {
        m_goodNews.start();
    }
    else
    {
        m_goodNews.stop();
    }

    emit m_desk.messageChanged();
}

// Added to the notice that it was sent, if that is still what stands there.
void NoticeLine::offerResults(const QString& command)
{
    if (m_message.about != About::Work || m_message.tone != Tone::Success)
    {
        return;
    }

    m_message.command = command;
    emit m_desk.messageChanged();
}

void NoticeLine::act()
{
    if (m_message.about == About::Session)
    {
        return m_desk.askToSignIn();
    }

    if (m_message.command.isEmpty())
    {
        return;
    }

    m_core->resultsDesk()->open({ m_message.command });
    say({});
}

// A lost connection stands until it is back; what else was said meanwhile is not taken away.
void NoticeLine::connection(bool ok, const QString& problem)
{
    if (ok && m_message.about == About::Connection)
    {
        say({});
    }

    if (!ok && m_desk.configured() && !problem.isEmpty())
    {
        say({ problem, Tone::Danger, About::Connection });
    }

    emit m_desk.changed();
}

QString NoticeLine::action() const
{
    if (m_message.about == About::Session)
    {
        return ConsoleDesk::tr("Sign in");
    }

    return m_message.command.isEmpty() ? QString() : ConsoleDesk::tr("Results");
}

} // namespace updraft::fleet_ui
