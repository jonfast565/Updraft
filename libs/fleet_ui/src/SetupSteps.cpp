#include "updraft/fleet_ui/SetupSteps.h"

#include <algorithm>

namespace updraft::fleet_ui
{

SetupSteps::SetupSteps(QObject* parent)
    : QObject(parent),
      m_rows({ "text", "line", "done", "topic" })
{}

QList<SetupSteps::Step> SetupSteps::all(const Facts& facts)
{
    const auto is = [](bool done)
    {
        return done ? State::Done : State::Open;
    };

    const auto admins = [&facts](State state)
    {
        return facts.admin ? state : State::Unknown;
    };

    QList<Step> steps =
    {
        {
            "fleet",
            tr("Choose the fleet's root certificate"),
            "set-up-a-fleet",
            is(facts.root),
            {},
            {}
        },
        {
            "keys",
            tr("Choose your approval key"),
            "approval-key",
            is(facts.key),
            {},
            {}
        },
        {
            "factor",
            tr("Set up a second factor"),
            "second-factor",
            admins(facts.factor),
            {},
            {}
        },
        {
            "server",
            tr("Let the server approve"),
            "let-the-server-approve",
            admins(facts.server),
            {},
            {}
        },
        {
            "machine",
            tr("Add a machine"),
            "add-a-machine",
            is(facts.machines > 0),
            {},
            {}
        },
        {
            "package",
            tr("Offer a package"),
            "offer-a-package",
            admins(facts.package),
            {},
            {}
        }
    };

    if (!facts.root)
    {
        steps[3].before = steps[4].before = QStringLiteral("fleet");
        steps[3].line = steps[4].line = tr("Needs the root certificate first");
    }
    else if (facts.factor == State::Open)
    {
        steps[3].before = QStringLiteral("factor");
        steps[3].line = tr("Needs your second factor first");
    }

    if (!facts.key)
    {
        steps[5].before = QStringLiteral("keys");
        steps[5].line = tr("Needs your approval key first");
    }

    return steps;
}

// Once there are machines, what is done needs no line any more, and what is left belongs to admins.
void SetupSteps::put(const Facts& facts)
{
    QList<QVariantMap> rows;

    m_steps.clear();

    if (facts.mayAdd && (facts.admin || facts.machines == 0))
    {
        m_steps = all(facts);
    }

    const auto open = [](const Step& step)
    {
        return step.state == State::Open;
    };

    if (std::ranges::any_of(m_steps, open))
    {
        for (const Step& step : m_steps)
        {
            if (step.state == State::Unknown || (!open(step) && facts.machines != 0))
            {
                continue;
            }

            rows << QVariantMap
            {
                {
                    "key",
                    step.key
                },
                {
                    "text",
                    step.text
                },
                {
                    "line",
                    open(step) ? step.line : QString()
                },
                {
                    "done",
                    !open(step)
                },
                {
                    "topic",
                    step.topic
                }
            };
        }
    }

    m_rows.put(rows);
    emit changed();
}

void SetupSteps::hide(bool on)
{
    m_hides = on;
    emit changed();
}

QString SetupSteps::first(const QString& key) const
{
    for (const Step& step : m_steps)
    {
        if (step.key == key && !step.before.isEmpty())
        {
            return step.before;
        }
    }

    return key;
}

} // namespace updraft::fleet_ui
