#include "updraft/ui/HelpDesk.h"

#include "updraft/model/HelpRequest.h"
#include "updraft/ui/Moments.h"
#include "updraft/ui_style/Theme.h"

#include <QHash>
#include <QLocale>

#include <utility>

namespace updraft::ui
{

using base::Json;
using ui_style::Tone;

namespace
{

QString q(const Json& j)
{
    return QString::fromStdString(j.asString());
}

QString moment(const Json& iso)
{
    const QDateTime at = Moments::parse(q(iso));
    return at.isValid() ? QLocale().toString(at.toLocalTime(), QLocale::ShortFormat) : QString();
}

}

HelpDesk::HelpDesk(PortalLink* link, QObject* parent)
    : QObject(parent),
      m_link(link)
{
    connect(link, &PortalLink::changed, this, &HelpDesk::connected);
    connect(link, &PortalLink::happened, this,
            [this](const QString& event)
            {
                if (event == u"helpChanged")
                {
                    load();
                }
            });
}

void HelpDesk::connected()
{
    const bool online = m_link->client().connected();
    if (std::exchange(m_online, online) == online)
    {
        return;
    }

    m_all = m_problems = {};
    m_offered = m_sending = m_attach = false; // what was shown is of an agent that is gone
    emit changed();

    if (!m_online)
    {
        return;
    }

    m_link->client().call("selfService", {},
                          [this](const ipc::Reply& r)
                          {
                              m_offered = r.error.empty() && r.result["help"].asBool();
                              emit changed();
                              load();
                          });
}

void HelpDesk::load()
{
    if (!m_offered)
    {
        return;
    }

    m_link->client().call("help", {},
                          [this](const ipc::Reply& r)
                          {
                              if (r.error.empty())
                              {
                                  m_all = r.result;
                              }

                              emit changed();
                          });
}

QVariantList HelpDesk::requests() const
{
    QVariantList out;

    for (const Json& r : m_all["requests"].array())
    {
        const std::string& state = r["state"].asString();
        const QString at = moment(r["changed"]);
        const QString line = state == "closed"  ? tr("Closed %1").arg(at)
                             : state == "taken" ? tr("Somebody has taken it, %1").arg(at)
                             : state == "sent"  ? tr("Sent %1").arg(at)
                                                : tr("Goes out when the fleet server can be reached");
        out << QVariantMap
        {
            {
                "title",
                r["subject"].asString() == HelpRequest::kRights
                    ? tr("Administrator rights")
                    : subjects().value(subjectAt(r["subject"].asString()))
            },
            {
                "line",
                line
            },
            {
                "note",
                q(r["note"])
            },
            {
                "tone",
                int(state == "taken"     ? Tone::Success
                    : state == "waiting" ? Tone::Warning
                                         : Tone::Neutral)
            }
        };
    }

    return out;
}

int HelpDesk::subjectAt(const std::string& code)
{
    const auto& all = HelpRequest::subjects();
    for (std::size_t i = 0; i < all.size(); ++i)
    {
        if (code == all[i].code)
        {
            return int(i);
        }
    }

    return -1;
}

QString HelpDesk::whyNot() const
{
    if (!m_offered)
    {
        return tr("An administrator has not switched this on.");
    }

    return m_all["left"].isNumber() && m_all["left"].asInt() == 0
               ? tr("At most %1 requests a day from this computer.").arg(HelpRequest::kPerDay)
               : QString();
}

QString HelpDesk::words() const
{
    const QString read = tr(
        "The people who look after this computer can read it. Their answer is shown to whoever is at the screen then.");
    return m_all["shared"].asBool() ? read + u' ' + tr("Everybody at this computer sees your request.") : read;
}

QStringList HelpDesk::subjects()
{
    static const QHash<QString, QString> words
    {
        {
            "slow",
            tr("The computer is slow")
        },
        {
            "program",
            tr("A program doesn't work")
        },
        {
            "device",
            tr("Printer or another device")
        },
        {
            "network",
            tr("Network or internet")
        },
        {
            "account",
            tr("Password or signing in")
        },
        {
            "other",
            tr("Something else")
        }
    };

    QStringList out;

    for (const auto& s : HelpRequest::subjects())
    {
        out << words.value(QString::fromLatin1(s.code), QString::fromLatin1(s.text));
    }

    return out;
}

// ---------- the form ----------

void HelpDesk::begin()
{
    if (!whyNot().isEmpty())
    {
        return;
    }

    m_subject = -1;
    m_note.clear();
    m_refused.clear();
    m_attach = false;
    m_problems = {};
    emit changed();
    emit asked();
}

void HelpDesk::setSubject(int i)
{
    if (i < 0 || i >= subjects().size() || std::exchange(m_subject, i) == i)
    {
        return;
    }

    emit changed();
}

void HelpDesk::setNote(const QString& text)
{
    if (std::exchange(m_note, text) != text)
    {
        emit changed();
    }
}

QString HelpDesk::noteProblem() const
{
    return m_note.size() > qsizetype(HelpRequest::kNote) ? tr("At most %1 characters.").arg(HelpRequest::kNote)
                                                         : QString();
}

QString HelpDesk::room() const
{
    const qsizetype left = qsizetype(HelpRequest::kNote) - m_note.size();
    return left >= 0 && left <= 100 ? tr("%1 characters left").arg(left) : QString();
}

void HelpDesk::setAttach(bool on)
{
    if (std::exchange(m_attach, on) == on)
    {
        return;
    }

    m_problems = {};

    if (on)
    {
        showProblems();
    }

    emit changed();
}

void HelpDesk::showProblems()
{
    m_link->client().call("helpProblems", {},
                          [this](const ipc::Reply& r)
                          {
                              if (!m_attach)
                              {
                                  return;
                              }

                              m_problems = r.error.empty() ? r.result : Json();

                              if (!r.error.empty())
                              {
                                  m_refused = reasonText(QString::fromStdString(r.error));
                              }

                              emit changed();
                          });
}

QStringList HelpDesk::problems() const
{
    QStringList out;

    for (const Json& p : m_problems["problems"].array())
    {
        out << moment(p["at"]) + QStringLiteral("  ") + q(p["text"]);
    }

    if (m_attach && m_problems.contains("token") && out.isEmpty())
    {
        out << tr("There are none.");
    }

    return out;
}

QString HelpDesk::whyNotSend() const
{
    if (m_sending)
    {
        return tr("It is being sent.");
    }

    if (m_subject < 0)
    {
        return tr("Choose what it is about.");
    }

    if (HelpRequest::subjects()[std::size_t(m_subject)].code == std::string("other") && m_note.trimmed().isEmpty())
    {
        return tr("Say what it is about.");
    }

    if (!noteProblem().isEmpty())
    {
        return noteProblem();
    }

    return m_attach && !m_problems.contains("token") ? tr("The problems are not here yet.") : QString();
}

void HelpDesk::send()
{
    if (!whyNotSend().isEmpty())
    {
        return;
    }

    m_sending = true;
    m_refused.clear();
    emit changed();
    Json p =
        Json().set("subject", HelpRequest::subjects()[std::size_t(m_subject)].code).set("note", m_note.toStdString());

    if (m_attach)
    {
        p.set("token", m_problems["token"]);
    }

    m_link->client().call("askForHelp", p,
                          [this](const ipc::Reply& r)
                          {
                              m_sending = false;
                              m_refused = reasonText(QString::fromStdString(r.error));

                              if (r.error == "problems-gone")
                              {
                                  m_problems = {};
                                  showProblems();
                              }

                              emit changed();

                              if (!r.error.empty())
                              {
                                  return;
                              }

                              load();
                              emit sent();
                          });
}

QString HelpDesk::reasonText(const QString& code)
{
    static const QHash<QString, QString> words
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
            "problems-gone",
            tr("Please look at the problems again.")
        },
        {
            "note",
            tr("The note has something in it that can't be sent.")
        }
    };

    return code.isEmpty() ? QString() : words.value(code, tr("It could not be sent."));
}

} // namespace updraft::ui
