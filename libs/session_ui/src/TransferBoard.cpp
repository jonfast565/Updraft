#include "updraft/session_ui/TransferBoard.h"

#include "updraft/session_ui/DiskWords.h"
#include "updraft/ui_style/Theme.h"

#include <algorithm>
#include <utility>

namespace updraft::fleet_ui
{

using files::Listed;
using State = files::FileBook::State;

TransferBoard::TransferBoard(QObject* parent)
    : QObject(parent),
      m_rows(
      {
          "text", "line", "by", "tone", "far", "depth", "sign", "canPause", "canResume", "canRemove", "whyNot", "here"
      })
{}

void TransferBoard::put(const std::vector<Machine>& machines)
{
    if (machines == m_machines)
    {
        return;
    }

    m_machines = machines;

    const auto isGone = [this](const auto& one)
    {
        return std::ranges::find(m_machines, one.first, &Machine::id) == m_machines.end();
    };

    std::erase_if(m_all, isGone);
    show();
}

TransferBoard::Found TransferBoard::find(const QString& key) const
{
    const qsizetype slash = key.lastIndexOf(u'/');
    const auto machine = m_all.find(key.left(slash));

    if (slash < 0 || machine == m_all.end())
    {
        return {};
    }

    const auto it = machine->second.find(key.mid(slash + 1).toULongLong());

    return it == machine->second.end() ? Found{} : Found{ machine->first, &it->second };
}

std::vector<Listed> TransferBoard::told(const QString& machine, const std::vector<Listed>& rows, bool all)
{
    std::vector<Listed> over;
    Rows& known = m_all[machine];
    Rows now = all ? Rows() : known;

    for (const Listed& one : rows)
    {
        const auto before = known.find(one.number);
        if (one.over() && (before == known.end() ? !all : !before->second.over()))
        {
            over.push_back(one);
        }

        now.insert_or_assign(one.number, one);
    }

    known = std::move(now);
    show();
    return over;
}

void TransferBoard::only(const QString& command)
{
    m_only = command.toStdString();
    show();
}

void TransferBoard::clear()
{
    m_machines.clear();
    m_all.clear();
    show();
}

int TransferBoard::travelling() const
{
    const auto travels = [](const auto& one)
    {
        const Listed& o = one.second;

        return !o.over() && o.mine && o.command.empty() &&
               (o.kind == files::Operation::Kind::Get || o.kind == files::Operation::Kind::Send);
    };

    int count = 0;

    for (const auto& [machine, rows] : m_all)
    {
        count += int(std::ranges::count_if(rows, travels));
    }

    return count;
}

// What runs, then what waits in its order, then what is over, the latest first.
std::vector<const Listed*> TransferBoard::shown(const QString& machine) const
{
    std::vector<const Listed*> some;
    const auto known = m_all.find(machine);

    if (known == m_all.end())
    {
        return some;
    }

    for (const auto& [number, one] : known->second)
    {
        if (m_only.empty() || one.command == m_only)
        {
            some.push_back(&one);
        }
    }

    const auto rank = [](const Listed& o)
    {
        return o.over() ? 2 : o.state == State::Running ? 0 : 1;
    };

    const auto isBefore = [&](const Listed* a, const Listed* b)
    {
        return rank(*a) != rank(*b) ? rank(*a) < rank(*b) : a->over() && a->changed > b->changed;
    };

    std::ranges::stable_sort(some, isBefore);
    return some;
}

QString TransferBoard::counted(int running, int waiting)
{
    return running && waiting ? tr("%1 running, %2 waiting").arg(running).arg(waiting)
           : running          ? tr("%1 running").arg(running)
           : waiting          ? tr("%1 waiting").arg(waiting)
                              : QString();
}

QString TransferBoard::summary() const
{
    int running = 0;
    int waiting = 0;
    int unlisted = 0;

    for (const Machine& machine : m_machines)
    {
        const auto ones = shown(machine.id);

        unlisted += ones.empty() && !machine.listable ? machine.open : 0;

        for (const Listed* one : ones)
        {
            running += one->state == State::Running;
            waiting += !one->over() && one->state != State::Running;
        }
    }

    return unlisted ? tr("%1 to do").arg(unlisted + running + waiting) : counted(running, waiting);
}

double TransferBoard::progress() const
{
    double sum = 0;
    int count = 0;

    for (const QVariantMap& row : m_rows.rows())
    {
        if (row[QStringLiteral("depth")].toInt() == 0 && row[QStringLiteral("far")].toDouble() >= 0)
        {
            sum += row[QStringLiteral("far")].toDouble();
            ++count;
        }
    }

    return count ? sum / count : -1;
}

bool TransferBoard::isOpen(const QString& machine) const
{
    return m_open.value(machine, m_machines.size() <= kFew);
}

void TransferBoard::toggle(const QString& key)
{
    const bool open = !isOpen(key);

    m_open[key] = open;
    show();

    if (open)
    {
        emit opened(key);
    }
}

void TransferBoard::ask(const QString& key, int what)
{
    if (const Found found = find(key); found.one)
    {
        emit asked(found.machine, *found.one, what);
    }
}

// How far a machine is with all of it: what is known of each operation, else what was said of the machine.
QVariantMap TransferBoard::head(const Machine& machine, const std::vector<const Listed*>& ones) const
{
    int running = 0;
    int waiting = 0;
    double sum = 0;

    for (const Listed* one : ones)
    {
        running += one->state == State::Running;
        waiting += !one->over() && one->state != State::Running;
        sum += one->over() ? 0 : std::max(0, one->thousandths()) / 1000.0;
    }

    const int open = running + waiting;
    const QString more = machine.more > 0 ? tr(" · %1 more").arg(machine.more) : QString();
    const bool said = ones.empty();
    return
    {
        { "key", machine.id },
        { "text", machine.name },
        {
            "line", said   ? machine.line
                    : open ? counted(running, waiting) + more
                           : tr("Nothing left to do") + more
        },
        { "by", QString() },
        { "tone", said ? machine.tone : int(running ? ui_style::Tone::Accent : ui_style::Tone::Neutral) },
        {
            "far", open           ? sum / open
                   : ones.empty() ? machine.progress
                                  : -1.0
        },
        { "depth", 0 },
        {
            "sign", ones.empty() && !machine.listable ? int(NoSign)
                    : isOpen(machine.id)              ? int(Minus)
                                                      : int(Plus)
        },
        { "canPause", false },
        { "canResume", false },
        { "canRemove", false },
        { "whyNot", QString() },
        { "here", false }
    };
}

QVariantMap TransferBoard::row(const Machine& machine, const Listed& one) const
{
    const Here here = m_here ? m_here(one) : Here();
    const bool may = machine.mayAlter || one.mine;
    const bool held = one.state == State::Paused;
    return
    {
        { "key", machine.id + u'/' + QString::number(one.number) },
        { "text", DiskWords::title(one) },
        { "line", here.problem.isEmpty() ? DiskWords::line(one) : here.problem },
        { "by", one.mine ? QString() : DiskWords::shown(one.by) },
        { "tone", DiskWords::tone(one) },
        { "far", one.over() || one.thousandths() < 0 ? -1.0 : one.thousandths() / 1000.0 },
        { "depth", 1 },
        { "sign", int(NoSign) },
        { "canPause", !one.over() && !held },
        { "canResume", held },
        { "canRemove", !one.over() },
        {
            "whyNot", !machine.whyNot.isEmpty() ? machine.whyNot
                      : may                     ? QString()
                                                : tr("You may only look here, and this one is somebody else's.")
        },
        { "here", one.state == State::Done && !here.places.isEmpty() }
    };
}

void TransferBoard::show()
{
    QList<QVariantMap> rows;

    for (const Machine& machine : m_machines)
    {
        const auto ones = shown(machine.id);

        rows << head(machine, ones);

        for (const Listed* one : isOpen(machine.id) ? ones : std::vector<const Listed*>())
        {
            rows << row(machine, *one);
        }
    }

    m_rows.put(rows);
    emit changed();
}

} // namespace updraft::fleet_ui
