#include "updraft/fleet_ui/ManageLists.h"

#include "updraft/fleet_ui/ManageDesk.h"
#include "updraft/manage/Machine.h"
#include "updraft/model/ApproverLabel.h"

#include <QCollator>
#include <QDateTime>
#include <QLocale>

#include <algorithm>
#include <array>
#include <map>
#include <utility>

namespace updraft::fleet_ui
{

using manage::AtStart;
using manage::LogLevel;
using manage::ServiceState;

namespace
{

QString clean(const std::string& s)
{
    return QString::fromStdString(ApproverLabel::revealed(s));
} // text the machine sent

}

// ---------- a table ----------

ManageList::ManageList(QList<Column> columns, int sort, bool down, QObject* parent)
    : QObject(parent),
      m_columns(std::move(columns)),
      m_rows({ "cells", "tone" }),
      m_sort(sort),
      m_down(down)
{}

QVariantList ManageList::columns() const
{
    QVariantList out;

    for (const Column& c : m_columns)
    {
        out << QVariantMap
        {
            {
                "text",
                c.text
            },
            {
                "chars",
                c.chars
            }
        };
    }

    return out;
}

void ManageList::setSearch(const QString& text)
{
    if (std::exchange(m_search, text) != text)
    {
        show();
    }
}

void ManageList::sortBy(int column)
{
    m_down = column == m_sort ? !m_down : m_columns.value(column).number; // of numbers the largest matter
    m_sort = column;
    show();
}

void ManageList::choose(const QString& key)
{
    m_chosen = key;
    emit changed();
}

void ManageList::setDoing(const QString& whyNot)
{
    m_whyNot = whyNot;
    emit changed();
}

QVariantMap ManageList::act(const char* op, const QString& text, const QString& whyNot) const
{
    const QString own = chosenWhyNot();
    return
    {
        { "op", op },
        { "text", text },
        {
            "why", !m_whyNot.isEmpty() ? m_whyNot
                   : !own.isEmpty()    ? own
                                       : whyNot
        }
    };
}

ManageList::State ManageList::state() const
{
    if (!m_loaded)
    {
        return Loading;
    }

    if (m_all.isEmpty())
    {
        return m_failed ? Failed : Empty;
    }

    return m_rows.count() == 0 ? NoMatch : Filled;
}

void ManageList::fill(QList<Row> rows, const std::string& reason)
{
    m_loaded = true;
    m_failed = !reason.empty();
    m_note = ManageDesk::reasonText(QString::fromStdString(reason));
    m_all = std::move(rows);

    if (std::none_of(m_all.begin(), m_all.end(),
                     [this](const Row& r)
                     {
                         return r.key == m_chosen;
                     }))
    {
        m_chosen.clear();
    }

    show();
}

void ManageList::clear()
{
    fill({}, {});
    m_loaded = false;
    setSearch({});
    emit changed();
}

void ManageList::show()
{
    QList<const Row*> some;

    const QString want = m_search.trimmed();
    for (const Row& r : m_all)
    {
        if (want.isEmpty() || r.also.contains(want, Qt::CaseInsensitive) ||
            r.cells.join(u'\n').contains(want, Qt::CaseInsensitive))
        {
            some << &r;
        }
    }

    QCollator words;
    words.setNumericMode(true);
    words.setCaseSensitivity(Qt::CaseInsensitive);
    std::stable_sort(some.begin(), some.end(),
                     [&](const Row* a, const Row* b)
                     {
                         const QVariant x = a->sorted.value(m_sort), y = b->sorted.value(m_sort);
                         const bool number = m_columns.value(m_sort).number;
                         const int order = !number                       ? words.compare(x.toString(), y.toString())
                                           : x.toDouble() < y.toDouble() ? -1
                                                                         : x.toDouble() > y.toDouble();
                         return order != 0 ? (m_down ? order > 0 : order < 0)
                                           : words.compare(a->cells.value(0), b->cells.value(0)) < 0;
                     });
    QList<QVariantMap> rows;

    for (const Row* r : some)
    {
        rows << QVariantMap
        {
            {
                "key",
                r->key
            },
            {
                "cells",
                r->cells
            },
            {
                "tone",
                r->tone
            }
        };
    }

    m_rows.put(rows);
    emit changed();
}

// ---------- services ----------

ServiceList::ServiceList(QObject* parent)
    : ManageList({ { tr("Name"), 30 }, { tr("State"), 10 }, { tr("At start"), 9 }, { tr("Description"), 46 } }, 0,
                 false, parent)
{}

void ServiceList::clear()
{
    m_services.clear();
    ManageList::clear();
}

void ServiceList::put(std::vector<manage::Service> all, const std::string& reason)
{
    struct Said
    {
        QString text;
        int tone;
    };

    static const std::map<ServiceState, Said> kStates
    {
        {
            ServiceState::Unknown,
            { tr("Unknown"), 1 }
        },
        {
            ServiceState::Running,
            { tr("Running"), 3 }
        },
        {
            ServiceState::Stopped,
            { tr("Stopped"), 1 }
        },
        {
            ServiceState::Failed,
            { tr("Failed"), 5 }
        },
        {
            ServiceState::Busy,
            { tr("Changing"), 2 }
        },
        {
            ServiceState::Finished,
            { tr("Done"), 1 }
        }
    };

    static const std::map<AtStart, QString> kStarts
    {
        {
            AtStart::Unknown,
            tr("Unknown")
        },
        {
            AtStart::On,
            tr("On")
        },
        {
            AtStart::Off,
            tr("Off")
        },
        {
            AtStart::Fixed,
            tr("Fixed")
        }
    };

    m_services = std::move(all);
    QList<Row> rows;

    for (const manage::Service& s : m_services)
    {
        const Said& state = kStates.at(s.state);
        Row r
        {
            QString::fromStdString(s.name),
            { clean(s.name), state.text, kStarts.at(s.atStart), clean(s.title) },
            {},
            state.tone,
            {}
        };

        for (const QString& c : std::as_const(r.cells))
        {
            r.sorted << c;
        }

        rows << r;
    }

    fill(std::move(rows), reason);
}

std::optional<manage::Service> ServiceList::one() const
{
    const auto it = std::find_if(m_services.begin(), m_services.end(),
                                 [this](const manage::Service& s)
                                 {
                                     return QString::fromStdString(s.name) == m_chosen;
                                 });
    return m_chosen.isEmpty() || it == m_services.end() ? std::nullopt : std::optional(*it);
}

QString ServiceList::about() const
{
    const auto s = one();

    if (!s)
    {
        return {};
    }

    return clean(s->name) + (s->title.empty() ? QString() : QStringLiteral("\n") + clean(s->title)) +
           (s->pid ? QStringLiteral("\n") + tr("Process %1").arg(s->pid) : QString());
}

QString ServiceList::chosenWhyNot() const
{
    const auto s = one();
    return !s ? tr("Choose a service first.") : ManageDesk::reasonText(QString::fromStdString(s->fixed));
}

QVariantList ServiceList::acts() const
{
    const auto s = one();
    const bool up = s && (s->state == ServiceState::Running || s->state == ServiceState::Busy),
               on = s && s->atStart == AtStart::On;
    const QString fixed =
        s && s->atStart == AtStart::Fixed ? ManageDesk::reasonText(QStringLiteral("start-fixed")) : QString();
    return
    {
        act("start", tr("Start"), up ? tr("It runs already.") : QString()),
        act("stop", tr("Stop…"), up ? QString() : tr("It does not run.")),
        act("restart", tr("Restart…"), up ? QString() : tr("It does not run.")),
        on ? act("disable", tr("Don't start with the system…"), fixed)
           : act("enable", tr("Start with the system"), fixed),
        peoplesAct()
    };
}

// A setting of the machine, not something this session does: it goes by the right to change settings.
QVariantMap ServiceList::peoplesAct() const
{
    const bool listed = !m_chosen.isEmpty() && m_peoples.contains(m_chosen);
    const QString own = listed ? QString() : chosenWhyNot();
    return
    {
        { "op", listed ? "unlet" : "let" },
        { "text", listed ? tr("Don't let people restart it…") : tr("Let people restart it…") },
        { "why", own.isEmpty() ? m_whyNotPeoples : own }
    };
}

void ServiceList::setPeoples(const QStringList& names, const QString& whyNot)
{
    m_peoples = names;
    m_whyNotPeoples = whyNot;
    emit changed();
}

// ---------- processes ----------

ProcessList::ProcessList(QObject* parent)
    : ManageList(
    {
        { tr("Name"), 22 },
        { tr("CPU %"), 7, true },
        { tr("Memory"), 10, true },
        { tr("User"), 13 },
        { tr("ID"), 8, true },
        { tr("Command"), 60 }
    },
                 1, true, parent)
{}

void ProcessList::clear()
{
    m_last = {};
    ManageList::clear();
}

void ProcessList::put(manage::ViewerSession::Processes all, const std::string& reason)
{
    std::map<std::pair<std::uint64_t, std::uint64_t>, std::uint64_t> before;

    for (const manage::Process& p : m_last.items)
    {
        before[{ p.pid, p.started }] = p.cpuMs;
    }

    const double span = m_last.ms && all.ms > m_last.ms ? double(all.ms - m_last.ms) * all.cores : 0;
    QList<Row> rows;

    for (const manage::Process& p : all.items)
    {
        const auto was = before.find({ p.pid, p.started });
        const bool known = span > 0 && was != before.end() && p.cpuMs >= was->second;
        const double load = known ? std::min(100.0, double(p.cpuMs - was->second) * 100 / span) : -1;
        rows << Row
        {
            key(p),
            {
                clean(p.name), known ? QLocale().toString(load, 'f', 1) : QString(),
                QLocale().formattedDataSize(qint64(p.memory), 0, QLocale::DataSizeTraditionalFormat), clean(p.user),
                QString::number(p.pid), clean(p.command)
            },
            { clean(p.name), load, double(p.memory), clean(p.user), double(p.pid), clean(p.command) },
            1,
            {}
        };
    }

    m_last = std::move(all);
    fill(std::move(rows), reason);
}

std::optional<manage::Process> ProcessList::one() const
{
    const auto it = std::find_if(m_last.items.begin(), m_last.items.end(),
                                 [this](const manage::Process& p)
                                 {
                                     return key(p) == m_chosen;
                                 });
    return m_chosen.isEmpty() || it == m_last.items.end() ? std::nullopt : std::optional(*it);
}

QString ProcessList::about() const
{
    const auto p = one();
    return p ? clean(p->command.empty() ? p->name : p->command) : QString();
}

QString ProcessList::chosenWhyNot() const
{
    const auto p = one();
    return !p ? tr("Choose a process first.") : ManageDesk::reasonText(QString::fromStdString(p->fixed));
}

QVariantList ProcessList::acts() const
{
    return { act("end", tr("End…")), act("kill", tr("Kill…")) };
}

// ---------- the log ----------

namespace
{

constexpr std::array<std::uint32_t, 6> kMinutes{ 10, 60, 6 * 60, 24 * 60, 7 * 24 * 60, 30 * 24 * 60 };

}

ManageLog::ManageLog(QObject* parent)
    : QObject(parent),
      m_rows({ "cells", "tone" })
{
    m_soon.setSingleShot(true);
    m_soon.setInterval(500);
    connect(&m_soon, &QTimer::timeout, this, &ManageLog::search);
}

QVariantList ManageLog::columns() const
{
    const auto column = [](const QString& text, int chars)
    {
        return QVariantMap{ { "text", text }, { "chars", chars } };
    };

    return { column(tr("Time"), 17), column(tr("Level"), 8), column(tr("Source"), 18), column(tr("Text"), 90) };
}

QStringList ManageLog::levels()
{
    return { tr("Errors"), tr("Warnings and worse"), tr("Information and worse"), tr("Everything") };
}

QStringList ManageLog::times()
{
    return
    {
        tr("Last 10 minutes"), tr("Last hour"), tr("Last 6 hours"), tr("Last day"), tr("Last week"), tr("Last 30 days")
    };
}

int ManageLog::time() const
{
    return int(std::find(kMinutes.begin(), kMinutes.end(), m_filter.minutes) - kMinutes.begin());
}

void ManageLog::setLevel(int level)
{
    if (level < 0 || level > int(LogLevel::Debug) || level == this->level())
    {
        return;
    }

    m_filter.level = LogLevel(level);
    again();
}

void ManageLog::setTime(int index)
{
    if (index < 0 || index >= int(kMinutes.size()) || index == time())
    {
        return;
    }

    m_filter.minutes = kMinutes[std::size_t(index)];
    again();
}

void ManageLog::setSource(const QString& source)
{
    const std::string s = manage::Limits::cut(source.trimmed().toStdString(), manage::Limits::kName);
    if (std::exchange(m_filter.source, s) != s)
    {
        again();
    }
}

void ManageLog::setText(const QString& text)
{
    const std::string s = manage::Limits::cut(text.toStdString(), manage::Limits::kName);
    if (std::exchange(m_filter.text, s) != s)
    {
        again();
    }
}

void ManageLog::setFollow(bool on)
{
    if (std::exchange(m_filter.follow, on) != on)
    {
        again();
    }
}

void ManageLog::setSources(const std::vector<std::string>& all)
{
    m_sources.clear();

    for (const std::string& s : all)
    {
        m_sources << QString::fromStdString(s);
    }

    m_sources.sort(Qt::CaseInsensitive);
    emit sourcesChanged();
}

// While one types it waits for a pause: each search is work for the machine.
void ManageLog::again()
{
    m_filter.most = manage::LogFilter{}.most;
    m_soon.start();
    emit changed();
}

void ManageLog::showMore()
{
    m_filter.most = manage::LogFilter::kMost;
    search();
}

void ManageLog::search()
{
    m_soon.stop();
    emit wanted();
}

void ManageLog::asked(std::uint32_t id)
{
    m_id = id;
    m_busy = id != 0;
    m_failed.clear();
    m_shown.clear();
    m_lines.clear();
    m_chosen.clear();
    m_left = 0;
    m_cut = m_early = false;
    m_reached = 0;
    show();
}

void ManageLog::add(const manage::Messages::Lines& lines)
{
    if (lines.id != m_id)
    {
        return; // of a search before this one
    }

    static const std::array<QString, 4> kLevels{ tr("Error"), tr("Warning"), tr("Info"), tr("Debug") };
    static constexpr std::array<int, 4> kTones{ 5, 4, 1, 1 };
    m_left += lines.left;

    for (const manage::LogLine& l : lines.items)
    {
        const QString key = QString::number(++m_next);
        const auto at = std::size_t(l.level);
        m_lines.insert(key, l);
        m_shown.prepend(
        {
            { "key", key },
            {
                "cells",
                QStringList
                {
                    QDateTime::fromMSecsSinceEpoch(l.ms).toString(
                        QStringLiteral("yyyy-MM-dd HH:mm:ss")),
                    kLevels[at], clean(l.source), clean(l.text)
                }
            },
            { "tone", kTones[at] }
        });
    }

    while (m_shown.size() > kKeep)
    {
        const QString oldest = m_shown.takeLast()["key"].toString();
        m_lines.remove(oldest);

        if (oldest == m_chosen)
        {
            m_chosen.clear();
        }
    }

    show();
}

void ManageLog::show()
{
    m_rows.put(m_shown);
    emit changed();
}

void ManageLog::done(std::uint32_t id, const std::string& reason)
{
    if (id != m_id)
    {
        return;
    }

    m_busy = false;
    m_cut = reason == manage::Machine::kCut;
    m_early = reason == manage::Machine::kEarly;

    if (!m_cut && !m_early)
    {
        m_failed = ManageDesk::reasonText(QString::fromStdString(reason));
    }

    emit changed();
}

void ManageLog::searched(const manage::Messages::Progress& p)
{
    if (p.id != m_id || !m_busy)
    {
        return;
    }

    m_reached = p.ms;
    m_progress = p.share / 1000.0;
    emit changed();
}

QString ManageLog::backTo() const
{
    const QDateTime t = QDateTime::fromMSecsSinceEpoch(qint64(m_reached));
    return t.date() == QDate::currentDate() ? t.toString(QStringLiteral("HH:mm"))
                                            : t.toString(QStringLiteral("yyyy-MM-dd HH:mm"));
}

QString ManageLog::nothing() const
{
    if (!m_early)
    {
        return tr("Nothing found");
    }

    return m_reached ? tr("Nothing found back to %1").arg(backTo()) : tr("Nothing found so far");
}

void ManageLog::clear()
{
    m_soon.stop();
    asked(0);
}

void ManageLog::choose(const QString& key)
{
    m_chosen = key;
    emit changed();
}

QString ManageLog::about() const
{
    const auto it = m_lines.find(m_chosen);
    return it == m_lines.end() ? QString() : clean(it->text);
}

ManageList::State ManageLog::state() const
{
    if (!m_shown.isEmpty())
    {
        return ManageList::Filled;
    }

    if (m_busy)
    {
        return ManageList::Loading;
    }

    return m_failed.isEmpty() ? ManageList::NoMatch : ManageList::Failed;
}

QString ManageLog::note() const
{
    if (!m_failed.isEmpty())
    {
        return m_failed;
    }

    if (m_left)
    {
        return tr("%n line(s) left out: they came faster than they could be shown.", nullptr, int(m_left));
    }

    if (m_early && m_reached && !m_shown.isEmpty())
    {
        return tr("Searched back to %1.").arg(backTo());
    }

    return m_cut && !m_shown.isEmpty() ? tr("The newest %1. Older ones match too.").arg(m_shown.size()) : QString();
}

} // namespace updraft::fleet_ui
