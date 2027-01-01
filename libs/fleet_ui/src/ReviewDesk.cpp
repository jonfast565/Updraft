#include "updraft/fleet_ui/ReviewDesk.h"

#include "updraft/console_core/ConsoleCore.h"

#include "updraft/console_core/PendingWatcher.h"
#include "updraft/fleet_forms/ApproverText.h"
#include "updraft/fleet_forms/SessionController.h"
#include "updraft/fleet_ui/ReviewKey.h"
#include "updraft/keys/ApprovalKey.h"

#include <algorithm>

namespace updraft::fleet_ui
{

using fleet::CommandReview;

ReviewDesk::ReviewDesk(ConsoleCore* core, QObject* parent)
    : QObject(parent),
      m_core(core),
      m_facts({ "name", "value" })
{
    const auto askReview = [this](const CommandReview& review, const std::vector<std::string>& older)
    {
        ask(review, older);
    };

    core->pending()->setAsk(askReview);

    const auto onChanged = [this]
    {
        m_problem.clear();
        open();
        emit changed();
    };

    connect(&m_key, &packager_ui::KeyModel::changed, this, onChanged);
    connect(core->session(), &SessionController::changed, this, &ReviewDesk::changed);
}

void ReviewDesk::facts(const CommandReview& review, RowsModel* into, bool withTexts)
{
    QList<QVariantMap> rows;
    const auto texts = review.texts();

    const auto below = [&texts](const std::string& name)
    {
        const auto hasName = [&](const CommandReview::Fact& t)
        {
            return t.name == name;
        };

        return std::ranges::any_of(texts, hasName);
    };

    for (const CommandReview::Fact& f : review.facts())
    {
        if (!withTexts && below(f.name))
        {
            continue;
        }

        rows << QVariantMap
        {
            {
                "key",
                QString::number(rows.size())
            },
            {
                "name",
                QString::fromStdString(f.name)
            },
            {
                "value",
                QString::fromStdString(f.value)
            }
        };
    }

    into->put(rows);
}

void ReviewDesk::ask(const CommandReview& review, const std::vector<std::string>& older)
{
    if (m_open)
    {
        return emit asked(); // what is being read stays
    }

    m_review = review;
    m_older = older.size();
    m_trouble = QString::fromStdString(review.problem(base::Time::now()));
    m_problem.clear();
    m_key.begin();
    m_open = true;
    open();
    emit changed();
    emit asked();
}

// With the key that is chosen, as far as it goes: a script is there to be read before anybody can approve it.
void ReviewDesk::open()
{
    if (!m_open)
    {
        return;
    }

    m_unread = m_trouble.isEmpty() ? ReviewKey::read(&*m_review, m_key.key()) : QString();
    facts(*m_review, &m_facts);

    if (!m_unread.isEmpty())
    {
        m_key.offerOther();
    }

    emit read();
}

QString ReviewDesk::title() const
{
    return m_review ? ApproverText::describe(m_review->command()) : QString();
}

QString ReviewDesk::first() const
{
    if (!m_review)
    {
        return {};
    }

    const QString who = QString::fromStdString(m_review->firstText());

    return genuine() ? tr("Approved first by %1. The approval is genuine.").arg(who)
                     : tr("Approved first by %1. %2").arg(who, m_trouble);
}

QString ReviewDesk::note() const
{
    return m_older == 0
               ? QString()
               : tr("Approve the oldest first: some of the same machines refuse the older commands (%1) once this one has run.")
                     .arg(m_older);
}

QVariantList ReviewDesk::texts() const
{
    QVariantList out;

    if (m_review)
    {
        for (const CommandReview::Fact& t : m_review->texts())
        {
            out << QVariantMap
            {
                {
                    "name",
                    t.name == "script.body" ? tr("Script") : QString::fromStdString(t.name)
                },
                {
                    "text",
                    QString::fromStdString(t.value)
                }
            };
        }
    }

    return out;
}

QString ReviewDesk::whyNotDeny() const
{
    return m_core->session()->gate()->may("operator") ? QString() : m_core->session()->gate()->why("operator");
}

QString ReviewDesk::whyNot() const
{
    if (!genuine())
    {
        return tr("Nobody should approve this one.");
    }

    if (const QString role = whyNotDeny(); !role.isEmpty())
    {
        return role;
    }

    if (!m_key.ready())
    {
        return m_review->scriptUnread() ? tr("Choose your key to read what it does.") : tr("Choose your approval key.");
    }

    return m_unread;
}

void ReviewDesk::approve()
{
    if (!m_open || !whyNot().isEmpty())
    {
        return;
    }

    const auto key = keys::ApprovalKey::load(m_key.key());
    const CommandReview::Approval approval =
        key.ok() ? m_review->approve(key.key, base::Time::now()) : CommandReview::Approval{ {}, key.error };

    if (approval.body.empty())
    {
        m_key.offerOther(); // perhaps it gave the first signature
    }

    m_problem = approval.body.empty() ? QString::fromStdString(approval.error) : m_key.accepted();

    if (!m_problem.isEmpty())
    {
        return emit changed();
    }

    decide({ PendingWatcher::Decision::Approve, QByteArray::fromStdString(approval.body) });
}

void ReviewDesk::deny()
{
    if (m_open && whyNotDeny().isEmpty())
    {
        decide({ PendingWatcher::Decision::Deny, {} });
    }
}

void ReviewDesk::decide(const PendingWatcher::Outcome& o)
{
    m_open = false;
    emit finished();
    m_core->pending()->decide(QString::fromStdString(m_review->command().id), o);
}

} // namespace updraft::fleet_ui
