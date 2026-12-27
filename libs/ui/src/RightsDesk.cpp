#include "updraft/ui/RightsDesk.h"

#include "updraft/model/AdminTerm.h"
#include "updraft/model/HelpRequest.h"
#include "updraft/ui_style/Theme.h"

#include <algorithm>
#include <map>
#include <utility>

namespace updraft::ui
{

using base::Json;
using ui_style::Tone;

namespace
{

constexpr qint64 kWarn = 5 * 60; // seconds before the end
constexpr int kReason = 200;     // as the history keeps it (AdminTerm::kText)

}

RightsDesk::RightsDesk(PortalLink* link, notify::Notifier* notifier, QObject* parent)
    : QObject(parent),
      m_link(link),
      m_notifier(notifier)
{
    connect(link, &PortalLink::changed, this, &RightsDesk::connected);
    connect(link, &PortalLink::happened, this,
            [this](const QString& event)
            {
                if (event == u"rightsChanged")
                {
                    load();
                }
            });
    m_tick.setInterval(5000);
    connect(&m_tick, &QTimer::timeout, this, &RightsDesk::tick);
}

void RightsDesk::connected()
{
    const bool online = m_link->client().connected();
    if (std::exchange(m_online, online) == online)
    {
        return;
    }

    m_now = {};
    m_offered = m_sending = false;
    m_tick.stop();
    emit changed();

    if (m_online)
    {
        load();
    }
}

// Whether there are any is asked each time: they are there as long as a time runs, also after everything was switched off.
void RightsDesk::load()
{
    m_link->client().call("rights", {},
                          [this](const ipc::Reply& r)
                          {
                              m_offered = r.error.empty();
                              take(m_offered ? r.result : Json());
                          });
}

void RightsDesk::take(const Json& now)
{
    const std::string before = m_now["state"].asString();
    const bool knew = m_now.isObject() && m_now["known"].asBool();
    m_now = now;
    m_since.start();
    m_refused = reasonText(now["result"].asString());
    const std::string& state = now["state"].asString();

    if (state == "running" && before != "running")
    {
        m_warned = left() <= kWarn; // the notice of its beginning says it

        if (knew)
        {
            m_notifier->notify(
            {
                QStringLiteral("rights"), QStringLiteral("rights/begin"),
                tr("You are an administrator now"),
                tr("For %1. What is open already may need you to sign out and in again.")
                    .arg(howLong(now["minutes"].asInt())),
                notify::Severity::Info, QStringLiteral("window")
            });
        }
    }

    if (state.empty() && !before.empty())
    {
        m_notifier->notify(
        {
            QStringLiteral("rights"), QStringLiteral("rights/end"), tr("Your time as administrator is over"),
            tr("What you opened meanwhile can keep the rights until you sign out."), notify::Severity::Info,
            QStringLiteral("window")
        });
    }

    if (running())
    {
        m_tick.start();
    }
    else
    {
        m_tick.stop();
    }

    emit changed();
}

void RightsDesk::tick()
{
    if (m_now["state"].asString() == "running" && left() <= kWarn && !std::exchange(m_warned, true))
    {
        m_notifier->notify(
        {
            QStringLiteral("rights"), QStringLiteral("rights/soon"), tr("Your time as administrator ends in 5 minutes"),
            tr("Finish what needs it."), notify::Severity::Warning, QStringLiteral("window")
        });
    }

    emit changed();
}

qint64 RightsDesk::left() const
{
    return std::max<qint64>(0, m_now["left_s"].asInt() - (m_since.isValid() ? m_since.elapsed() / 1000 : 0));
}

QString RightsDesk::howLong(qint64 minutes)
{
    if (minutes % (24 * 60) == 0 && minutes > 0)
    {
        return minutes == 24 * 60 ? tr("1 day") : tr("%1 days").arg(minutes / (24 * 60));
    }

    if (minutes % 60 == 0 && minutes > 0)
    {
        return minutes == 60 ? tr("1 hour") : tr("%1 hours").arg(minutes / 60);
    }

    return minutes == 1 ? tr("1 minute") : tr("%1 minutes").arg(minutes);
}

QString RightsDesk::line() const
{
    if (m_now["state"].asString() == "kept")
    {
        return tr("Your administrator rights are over, but could not be taken back yet.");
    }

    if (running())
    {
        const qint64 m = (left() + 59) / 60, h = m / 60;

        if (m == 0)
        {
            return tr("Your time as administrator is ending");
        }

        return tr("Administrator for %1 more")
            .arg(h >= 48   ? tr("%1 days").arg(h / 24)
                 : m > 120 ? tr("%1 h %2 min").arg(h).arg(m % 60)
                           : howLong(m));
    }

    if (m_now["doing"].asBool())
    {
        return tr("You are being made an administrator.");
    }

    if (!canBecome() && !canAsk())
    {
        return reasonText(m_now["why_not"].asString());
    }

    return canBecome() ? tr("You may administer this computer for a time.") : tr("Somebody has to allow it.");
}

int RightsDesk::tone() const
{
    return int(m_now["state"].asString() == "kept" ? Tone::Danger : running() ? Tone::Warning : Tone::Neutral);
}

// ---------- the form ----------

std::vector<int> RightsDesk::minutes() const
{
    return AdminTerm::lengths(m_asking ? HelpRequest::kMostMinutes : m_now["may"].asInt());
}

QStringList RightsDesk::lengths() const
{
    QStringList out;

    for (const int m : minutes())
    {
        out << howLong(m);
    }

    return out;
}

void RightsDesk::begin(bool asking)
{
    if (asking ? !canAsk() : !canBecome())
    {
        return;
    }

    m_asking = asking;
    m_reason.clear();
    m_refused.clear();
    const auto all = minutes();
    const auto hour = std::find(all.begin(), all.end(), 60);
    m_length = hour == all.end() ? int(all.size()) - 1 : int(hour - all.begin());
    emit changed();
    emit asked();
}

void RightsDesk::setLength(int i)
{
    if (i < 0 || i >= int(minutes().size()) || std::exchange(m_length, i) == i)
    {
        return;
    }

    emit changed();
}

void RightsDesk::setReason(const QString& text)
{
    if (std::exchange(m_reason, text) != text)
    {
        emit changed();
    }
}

QString RightsDesk::reasonProblem() const
{
    return m_reason.size() > kReason ? tr("At most %1 characters.").arg(kReason) : QString();
}

QString RightsDesk::whyNotSend() const
{
    if (m_sending)
    {
        return tr("It is being sent.");
    }

    if (m_reason.trimmed().isEmpty())
    {
        return tr("Say what for.");
    }

    return reasonProblem();
}

void RightsDesk::send()
{
    if (!whyNotSend().isEmpty())
    {
        return;
    }

    m_sending = true;
    m_refused.clear();
    emit changed();
    const Json p = Json().set("minutes", minutes().at(std::size_t(m_length))).set("reason", m_reason.toStdString());
    m_link->client().call(m_asking ? "askForRights" : "becomeAdmin", p,
                          [this](const ipc::Reply& r)
                          {
                              m_sending = false;
                              m_refused = reasonText(r.error);
                              emit changed();

                              if (!r.error.empty())
                              {
                                  return;
                              }

                              load();
                              emit sent();
                          });
}

void RightsDesk::end()
{
    if (!running())
    {
        return;
    }

    m_link->client().call("endRights", {},
                          [this](const ipc::Reply& r)
                          {
                              if (!r.error.empty())
                              {
                                  m_refused = reasonText(r.error);
                              }

                              emit changed();
                              load();
                          });
}

QString RightsDesk::reasonText(const std::string& code)
{
    static const std::map<std::string, QString> words
    {
        {
            "off",
            tr("An administrator has switched this off.")
        },
        {
            "too-many",
            tr("There were too many requests today.")
        },
        {
            "too-long",
            tr("That is longer than allowed.")
        },
        {
            "unchanged",
            tr("You are an administrator already.")
        },
        {
            "no-admin-group",
            tr("This computer has no group of administrators.")
        },
        {
            "rights-ending",
            tr("The last time is just ending. Try again in a moment.")
        },
        {
            "note",
            tr("The reason has something in it that can't be sent.")
        },
        {
            "no-rights",
            tr("They are over already.")
        },
        {
            "not-local",
            tr("Your account is not one of this computer's own.")
        },
        {
            "system-account",
            tr("The system's own accounts stay as they are.")
        },
        {
            "admin-unknown",
            tr("Whether you are an administrator can't be told here.")
        },
        {
            "not-listed",
            tr("You are no longer allowed to do this without asking.")
        },
        {
            "busy",
            tr("Somebody else is being made an administrator. Try again in a moment.")
        },
        {
            "reason",
            tr("Say what for.")
        },
        {
            "note-missing",
            tr("Say what for.")
        },
        {
            "account-locked",
            tr("Your account is locked.")
        },
        {
            "rights",
            tr("That length can't be asked for.")
        },
        {
            "failed",
            tr("The system did not allow the change.")
        }
    };

    if (code.empty())
    {
        return {};
    }

    const auto it = words.find(code);
    return it == words.end() ? tr("That did not work.") : it->second;
}

} // namespace updraft::ui
