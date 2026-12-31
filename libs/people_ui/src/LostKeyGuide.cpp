#include "updraft/people_ui/LostKeyGuide.h"

#include "updraft/console_core/ConsoleCore.h"
#include "updraft/fleet_forms/SessionController.h"

#include <algorithm>

namespace updraft::fleet_ui
{

LostKeyGuide::LostKeyGuide(ConsoleCore* core, ApproversDesk* approvers, QObject* parent)
    : QObject(parent),
      m_core(core),
      m_approvers(approvers),
      m_steps({ "text", "verb", "whyNot", "done" })
{
    connect(approvers, &ApproversDesk::changed, this, &LostKeyGuide::show);
    connect(core->session(), &SessionController::changed, this, &LostKeyGuide::show);
}

QStringList LostKeyGuide::choices()
{
    return
    {
        tr("A person's key or computer"), tr("The fleet server's key"), tr("A machine"), tr("A program's access key"),
        tr("The main key is lost"), tr("The main key was stolen")
    };
}

void LostKeyGuide::begin()
{
    m_what = -1;
    m_person.clear();
    m_people.clear();
    m_serverBefore.clear();
    m_serverListed = false;
    show();
}

void LostKeyGuide::setWhat(int what)
{
    if (what == m_what)
    {
        return;
    }

    begin(); // what was done before is no longer of interest
    m_what = std::clamp(what, -1, int(MainStolen));
    show();
}

QStringList LostKeyGuide::people() const
{
    QStringList names;

    for (const auto& one : m_people)
    {
        names << one.second;
    }

    return names;
}

int LostKeyGuide::person() const
{
    const auto isChosen = [this](const auto& one)
    {
        return one.first == m_person;
    };

    const auto at = std::ranges::find_if(m_people, isChosen);

    return at == m_people.end() ? -1 : int(at - m_people.begin());
}

void LostKeyGuide::setPerson(int at)
{
    m_person = at >= 0 && at < m_people.size() ? m_people[at].first : std::string();
    show();
}

QString LostKeyGuide::words() const
{
    switch (m_what)
    {
    case Person:
        return tr("If you aren't sure, treat it as stolen.");
    case Server:
        return tr("Whoever has it can approve versions, settings and software, but no scripts.");
    case Machine:
        return tr("Its key proves only which machine it is.");
    case Program:
        return tr("Whoever has it can do what was ticked for it.");
    case MainLost:
        return tr(
            "Use the copy. Without one, machines go on until the certificates end, but nobody can be added or renewed.");
    case MainStolen:
        return tr(
            "Whoever has it decides everything in this fleet. Set up a new fleet with a new main key, and join every machine again.");
    default:
        return {};
    }
}

QString LostKeyGuide::admin() const
{
    const RoleGate* gate = m_core->session()->gate();

    return !m_core->session()->person() ? tr("Sign in to the fleet server first.")
           : gate->may("admin")         ? QString()
                                        : gate->why("admin");
}

bool LostKeyGuide::listed(const std::string& id) const
{
    const auto& file = m_approvers->work()->file();

    return file && file->find(id);
}

QString LostKeyGuide::serverRequest() const
{
    return m_approvers->waitingOf(m_approvers->work()->approver());
}

QList<LostKeyGuide::One> LostKeyGuide::personSteps() const
{
    const QString why = admin();
    const bool gone = !m_person.empty() && m_approvers->work()->file() && !listed(m_person);
    const QString whyNotRevoke = !why.isEmpty()     ? why
                                 : m_person.empty() ? tr("Choose the person first.")
                                                    : m_approvers->whyNot();
    return
    {
        {
            QStringLiteral("revoke"), tr("Revoke the key. Machines refuse it from their next check on."),
            tr("Revoke…"), gone ? QString() : whyNotRevoke, gone
        },
        {
            QStringLiteral("accounts"), tr("If the computer is gone, reset their password. That ends their sessions."),
            tr("Accounts"), why
        },
        {
            QStringLiteral("new"),
            tr("They make a new key on their own computer, under a new name. Then grant it here."), tr("New key…")
        }
    };
}

QList<LostKeyGuide::One> LostKeyGuide::serverSteps() const
{
    const QString why = admin();
    const QJsonObject& approver = m_approvers->work()->approver();
    const QString account = approver.value(u"account").toString();
    const QString next = approver.value(u"next")[u"account"].toString();
    const bool replaced = !m_serverBefore.isEmpty() && ((!account.isEmpty() && account != m_serverBefore) ||
                                                        (!next.isEmpty() && next != m_serverBefore));
    const QString waits = replaced ? serverRequest() : QString();
    const bool cleaned = m_serverListed && !replaced && !listed(m_serverBefore.toStdString());
    const bool granted = replaced && listed(account.toStdString()) && !listed(m_serverBefore.toStdString());
    return
    {
        {
            QStringLiteral("clean"),
            tr("If somebody got into the server, revoke its key now and set the server up afresh. If not, go on."),
            tr("Revoke…"),
            cleaned                                 ? QString()
            : !why.isEmpty()                        ? why
            : !listed(m_serverBefore.toStdString()) ? tr("Its key was not granted.")
                                                    : m_approvers->whyNot(),
            cleaned
        },
        {
            QStringLiteral("replace"), tr("Have the server make a new key, under a new name."), tr("Replace…"),
            !why.isEmpty()                  ? why
            : m_approvers->serverApproves() ? QString()
                                            : tr("This server has no key."),
            replaced
        },
        {
            QStringLiteral("grant"), tr("Grant the new key in place of the old one. That revokes the old one."),
            tr("Show it"),
            !why.isEmpty()    ? why
            : waits.isEmpty() ? tr("No new key waits yet.")
                              : QString(),
            granted
        }
    };
}

void LostKeyGuide::show()
{
    if (const auto& file = m_approvers->work()->file())
    {
        for (const Account& account : file->accounts)
        {
            const QPair<std::string, QString> one(account.id, QString::fromStdString(account.name()));
            if (account.kind == Account::Kind::Person && !m_people.contains(one))
            {
                m_people << one;
            }
        }
    }

    if (m_serverBefore.isEmpty())
    {
        m_serverBefore = m_approvers->work()->approver().value(u"account").toString();
    }

    m_serverListed = m_serverListed || listed(m_serverBefore.toStdString());

    QList<One> all;

    switch (m_what)
    {
    case Person:
        all = personSteps();
        break;
    case Server:
        all = serverSteps();
        break;
    case Machine:
        all =
        {
            {
                QStringLiteral("joining"),
                tr("Choose the machine and shut it out."),
                tr("Joining"),
                admin()
            },
            {
                QStringLiteral("passwords"),
                tr("Change the passwords that were in its scripts.")
            }
        };

        break;
    case Program:
        all =
        {
            {
                QStringLiteral("programs"),
                tr("Revoke it."),
                tr("Access keys")
            },
            {
                QStringLiteral("again"),
                tr("Make a new one for the program.")
            }
        };

        break;
    case MainLost:
        all =
        {
            {
                QStringLiteral("main"),
                tr("Look whether this computer still keeps it, and save a copy."),
                tr("Main key")
            },
            {
                QStringLiteral("before"),
                tr("Without any copy, set up a new fleet before the certificates end.")
            }
        };

        break;
    default:
        break;
    }

    QList<QVariantMap> rows;

    for (const One& one : all)
    {
        rows << QVariantMap
        {
            {
                "key",
                one.key
            },
            {
                "text",
                one.text
            },
            {
                "verb",
                one.verb
            },
            {
                "whyNot",
                one.whyNot
            },
            {
                "done",
                one.done
            }
        };
    }

    m_steps.put(rows);
    emit changed();
}

void LostKeyGuide::take(const QString& step)
{
    const int row = m_steps.rowOf(step);
    if (row < 0 || !m_steps.rows()[row].value("whyNot").toString().isEmpty() ||
        m_steps.rows()[row].value("done").toBool())
    {
        return;
    }

    if (step == u"revoke" || step == u"clean")
    {
        const QString account = step == u"clean" ? m_serverBefore : QString::fromStdString(m_person);

        m_approvers->setChosen(QStringLiteral("id:") + account);
        m_approvers->revoke();
    }
    else if (step == u"replace")
    {
        m_approvers->askNewName();
    }
    else
    {
        emit wanted(step == u"grant" ? QStringLiteral("ask:") + serverRequest() : step);
    }
}

} // namespace updraft::fleet_ui
