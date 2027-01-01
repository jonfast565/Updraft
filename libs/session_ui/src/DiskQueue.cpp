#include "updraft/session_ui/DiskQueue.h"

#include "updraft/session_ui/DiskWords.h"

#include <algorithm>
#include <utility>

namespace updraft::fleet_ui
{

using files::Listed;
using State = files::FileBook::State;

DiskQueue::DiskQueue(QObject* parent)
    : QObject(parent),
      m_rows({ "title", "line", "by", "tone", "progress", "canPause", "canResume", "canRemove", "whyNot", "here" })
{}

void DiskQueue::setMayAlter(bool all)
{
    m_mayAlter = all;
    show();
}

const Listed* DiskQueue::find(const QString& key) const
{
    const auto it = m_all.find(key.toULongLong());

    return it == m_all.end() ? nullptr : &it->second;
}

std::vector<Listed> DiskQueue::told(const std::vector<Listed>& rows, bool all)
{
    std::vector<Listed> over;
    std::map<std::uint64_t, Listed> now = all ? std::map<std::uint64_t, Listed>() : m_all;

    for (const Listed& one : rows)
    {
        const auto before = m_all.find(one.number);
        if (one.over() && (before == m_all.end() ? !all : !before->second.over()))
        {
            over.push_back(one);
        }

        now.insert_or_assign(one.number, one);
    }

    m_all = std::move(now);
    show();
    return over;
}

void DiskQueue::clear()
{
    m_all.clear();
    show();
}

int DiskQueue::travelling() const
{
    const auto travels = [](const auto& one)
    {
        const Listed& o = one.second;

        return !o.over() && o.mine && o.command.empty() &&
               (o.kind == files::Operation::Kind::Get || o.kind == files::Operation::Kind::Send);
    };

    return int(std::ranges::count_if(m_all, travels));
}

QString DiskQueue::summary() const
{
    int running = 0;
    int waiting = 0;

    for (const auto& [number, one] : m_all)
    {
        running += one.state == State::Running;
        waiting += !one.over() && one.state != State::Running;
    }

    return running && waiting ? tr("%1 running, %2 waiting").arg(running).arg(waiting)
           : running          ? tr("%1 running").arg(running)
           : waiting          ? tr("%1 waiting").arg(waiting)
                              : QString();
}

double DiskQueue::progress() const
{
    double sum = 0;
    int count = 0;

    for (const auto& [number, one] : m_all)
    {
        if (!one.over())
        {
            sum += std::max(0, one.thousandths()) / 1000.0;
            ++count;
        }
    }

    return count ? sum / count : -1;
}

QVariantMap DiskQueue::row(const Listed& one) const
{
    const Here here = m_here ? m_here(one) : Here();
    const bool may = m_mayAlter || one.mine;
    const bool held = one.state == State::Paused;
    return
    {
        { "key", QString::number(one.number) },
        { "title", DiskWords::title(one) },
        { "line", here.problem.isEmpty() ? DiskWords::line(one) : here.problem },
        { "by", one.mine ? QString() : DiskWords::shown(one.by) },
        { "tone", DiskWords::tone(one) },
        { "progress", one.over() || one.thousandths() < 0 ? -1.0 : one.thousandths() / 1000.0 },
        { "canPause", !one.over() && !held },
        { "canResume", held },
        { "canRemove", !one.over() },
        { "whyNot", may ? QString() : tr("You may only look here, and this one is somebody else's.") },
        { "here", one.state == State::Done && !here.places.isEmpty() }
    };
}

// What runs, then what waits in its order, then what is over, the latest first.
void DiskQueue::show()
{
    std::vector<const Listed*> some;

    for (const auto& [number, one] : m_all)
    {
        some.push_back(&one);
    }

    const auto rank = [](const Listed& o)
    {
        return o.over() ? 2 : o.state == State::Running ? 0 : 1;
    };

    const auto isBefore = [&](const Listed* a, const Listed* b)
    {
        return rank(*a) != rank(*b) ? rank(*a) < rank(*b)
                                    : a->over() && a->changed != b->changed && a->changed > b->changed;
    };

    std::ranges::stable_sort(some, isBefore);

    QList<QVariantMap> rows;

    for (const Listed* one : some)
    {
        rows << row(*one);
    }

    m_rows.put(rows);
    emit changed();
}

} // namespace updraft::fleet_ui
