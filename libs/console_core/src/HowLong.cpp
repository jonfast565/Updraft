#include "updraft/console_core/HowLong.h"

#include "updraft/fleet/AccountChange.h"
#include "updraft/model/AdminTerm.h"

#include <algorithm>
#include <utility>

namespace updraft::fleet_ui
{

using fleet::AccountChange;

HowLong::HowLong(Ends ends, QObject* parent)
    : QObject(parent),
      m_usual(AdminTerm::lengths(AccountChange::kUsualMinutes)),
      m_ends(ends)
{
    set(60);
}

QStringList HowLong::names() const
{
    QStringList out;

    for (const int m : m_usual)
    {
        out << QString::fromStdString(AccountChange::howLong(m));
    }

    out << tr("Another number of minutes…");

    if (m_ends == Ends::OrNever)
    {
        out << tr("For good");
    }

    return out;
}

void HowLong::setChosen(int at)
{
    if (at < 0 || at >= names().size() || std::exchange(m_chosen, at) == at)
    {
        return;
    }

    emit changed();
}

void HowLong::setMinutes(const QString& text)
{
    if (std::exchange(m_minutes, text) != text)
    {
        emit changed();
    }
}

void HowLong::set(int minutes)
{
    const auto it = std::ranges::find(m_usual, minutes);

    m_minutes = minutes > 0 ? QString::number(minutes) : QString();
    m_chosen = minutes == 0 && m_ends == Ends::OrNever ? int(m_usual.size()) + 1 : int(it - m_usual.begin());
    emit changed();
}

std::optional<int> HowLong::value() const
{
    if (m_chosen < int(m_usual.size()))
    {
        return m_usual[std::size_t(m_chosen)];
    }

    if (!typing())
    {
        return 0;
    }

    bool ok = false;
    const qint64 n = m_minutes.trimmed().toLongLong(&ok);

    return ok && AccountChange::validMinutes(n) ? std::optional(int(n)) : std::nullopt;
}

QString HowLong::problem() const
{
    return value() ? QString() : tr("%1 minutes or more.").arg(AccountChange::kLeastMinutes);
}

QString HowLong::hint() const
{
    const auto currentValue = value();

    return currentValue && (*currentValue == 0 || *currentValue > AccountChange::kUsualMinutes) &&
                   m_ends == Ends::OrNever
               ? tr("Your account needs the right “unlimited-time” for this.")
               : QString();
}

} // namespace updraft::fleet_ui
