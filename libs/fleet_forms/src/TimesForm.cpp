#include "updraft/fleet_forms/TimesForm.h"

#include "Span.h"
#include "updraft/base/LocalDateTime.h"
#include "updraft/base/LocalTime.h"
#include "updraft/day_rules/DayRule.h"
#include "updraft/qt_convert/QtTime.h"

#include <QDateTime>
#include <QLocale>
#include <QString>
#include <QTime>
#include <QVariantMap>

#include <algorithm>
#include <cstdlib>
#include <iterator>

namespace updraft::fleet_ui
{

using fleet::RuleTimes;
using fleet::TaskSchedule;

namespace
{

const Span kIntervals[] =
{
    {
        15,
        QT_TRANSLATE_NOOP("TimesForm", "Every 15 minutes")
    },
    {
        30,
        QT_TRANSLATE_NOOP("TimesForm", "Every 30 minutes")
    },
    {
        60,
        QT_TRANSLATE_NOOP("TimesForm", "Every hour")
    },
    {
        120,
        QT_TRANSLATE_NOOP("TimesForm", "Every 2 hours")
    },
    {
        240,
        QT_TRANSLATE_NOOP("TimesForm", "Every 4 hours")
    },
    {
        360,
        QT_TRANSLATE_NOOP("TimesForm", "Every 6 hours")
    },
    {
        720,
        QT_TRANSLATE_NOOP("TimesForm", "Every 12 hours")
    },
    {
        2880,
        QT_TRANSLATE_NOOP("TimesForm", "Every 2 days")
    },
    {
        10080,
        QT_TRANSLATE_NOOP("TimesForm", "Every 7 days")
    }
};

const Span kWaits[] =
{
    {
        30,
        QT_TRANSLATE_NOOP("TimesForm", "30 minutes")
    },
    {
        120,
        QT_TRANSLATE_NOOP("TimesForm", "2 hours")
    },
    {
        480,
        QT_TRANSLATE_NOOP("TimesForm", "8 hours")
    },
    {
        1439,
        QT_TRANSLATE_NOOP("TimesForm", "The whole day")
    }
};

constexpr int kHourly = 2;
constexpr int kTwoHours = 1;
constexpr int kLastsDays = 90;
constexpr int kNext = 6;

// The first that is at least that long.
template <std::size_t N>
int indexOf(const Span (&all)[N], int minutes)
{
    const auto matches = [&](const Span& s)
    {
        return s.minutes >= minutes;
    };

    const auto it = std::find_if(std::begin(all), std::end(all), matches);

    return it == std::end(all) ? int(N) - 1 : int(it - std::begin(all));
}

template <std::size_t N>
QStringList textsOf(const Span (&all)[N])
{
    QStringList out;

    for (const Span& s : all)
    {
        out << TimesForm::tr(s.text);
    }

    return out;
}

base::LocalDateTime local(const QDate& d, const QTime& t = QTime(0, 0))
{
    return { d.year(), d.month(), d.day(), t.hour(), t.minute(), 0 };
}

}

QDate TimesForm::dayOf(const QString& text)
{
    return text.size() == 10 ? QDate::fromString(text, Qt::ISODate) : QDate();
}

QTime TimesForm::timeOf(const QString& text)
{
    return text.size() == 5 ? QTime::fromString(text, QStringLiteral("HH:mm")) : QTime();
}

void TimesForm::begin(const QString& name, const std::optional<TaskSchedule>& as)
{
    const TaskSchedule schedule = as.value_or(TaskSchedule{});

    m_on = as.has_value();
    m_name = as ? QString::fromStdString(schedule.name) : name.left(int(TaskSchedule::kMaxName));
    m_kind = int(schedule.kind);
    m_days = schedule.days;

    const bool once = schedule.kind == TaskSchedule::Kind::Once;

    m_time = QTime(0, 0)
                 .addSecs(60 * (once ? schedule.date.minuteOfDay() : schedule.atMinute))
                 .toString(QStringLiteral("HH:mm"));

    const base::LocalDateTime last =
        base::LocalTime::addDays(base::LocalTime::fromUtc(schedule.until), -1); // `until` is the first moment after it
    const QDate day = !as    ? QDate::currentDate().addDays(kLastsDays)
                      : once ? QDate(schedule.date.year, schedule.date.month, schedule.date.day)
                             : QDate(last.year, last.month, last.day);

    m_date = day.toString(Qt::ISODate);
    m_interval = as ? indexOf(kIntervals, schedule.everyMinutes) : kHourly;
    m_wait = as ? indexOf(kWaits, schedule.windowMinutes) : kTwoHours;

    const bool words = schedule.kind == TaskSchedule::Kind::Rule;

    m_rule = words ? QString::fromStdString(schedule.rule.text()) : tr("every weekday at 09:00");
    m_from = words ? QString::fromStdString(RuleTimes::writeDay(schedule.rule.start()))
                   : QDate::currentDate().toString(Qt::ISODate); // sent again, every other week keeps its rhythm
    m_page = 0;
    look();
}

template <class T>
void TimesForm::put(T* field, const T& value)
{
    if (*field == value)
    {
        return;
    }

    *field = value;

    look();
}

void TimesForm::setOn(bool on)
{
    put(&m_on, on);
}

void TimesForm::setName(const QString& name)
{
    put(&m_name, name);
}

void TimesForm::setTime(const QString& time)
{
    put(&m_time, time.trimmed());
}

void TimesForm::setDate(const QString& date)
{
    put(&m_date, date.trimmed());
}

void TimesForm::setInterval(int i)
{
    if (i >= 0 && i < int(std::size(kIntervals)))
    {
        put(&m_interval, i);
    }
}

void TimesForm::setWait(int i)
{
    if (i >= 0 && i < int(std::size(kWaits)))
    {
        put(&m_wait, i);
    }
}

// The day of a single run is tomorrow until somebody says otherwise, and a last day is some time off.
void TimesForm::setKind(int kind)
{
    if (kind < Daily || kind > Words || kind == m_kind)
    {
        return;
    }

    if ((kind == Once) != (m_kind == Once))
    {
        m_date = QDate::currentDate().addDays(kind == Once ? 1 : kLastsDays).toString(Qt::ISODate);
    }

    put(&m_kind, kind);
}

void TimesForm::toggleDay(int day)
{
    if (day < 0 || day > 6)
    {
        return;
    }

    if (m_days.erase(day + 1) == 0)
    {
        m_days.insert(day + 1);
    }

    look();
}

QVariantList TimesForm::days() const
{
    QVariantList out;

    for (int d = 1; d <= 7; ++d)
    {
        out << QVariantMap
        {
            {
                "text",
                QLocale().dayName(d, QLocale::ShortFormat)
            },
            {
                "name",
                QLocale().dayName(d)
            },
            {
                "on",
                m_days.count(d) > 0
            }
        };
    }

    return out;
}

QStringList TimesForm::intervals() const
{
    return textsOf(kIntervals);
}

QStringList TimesForm::waits() const
{
    return textsOf(kWaits);
}

QString TimesForm::about() const
{
    return tr(
        "The machines keep the script and run it by their own clock, also when the fleet server can't be reached. Before each run they check that you may still approve scripts.\n\n"
        "A machine that joins later doesn't get it. The fleet server sees the name and the times, but not the script.");
}

QString TimesForm::nameProblem() const
{
    return m_on ? QString::fromStdString(TaskSchedule::nameProblem(m_name.toStdString())) : QString();
}

QString TimesForm::timeProblem() const
{
    return !m_on || m_kind == Every || m_kind == Words || timeOf(m_time).isValid() ? QString()
                                                                                   : tr("A time like 03:00");
}

QString TimesForm::dateProblem() const
{
    if (!m_on)
    {
        return {};
    }

    if (!dayOf(m_date).isValid())
    {
        return tr("A date like %1").arg(QDate::currentDate().addDays(kLastsDays).toString(Qt::ISODate));
    }

    auto currentMade = made();

    if (!currentMade || !nameProblem().isEmpty())
    {
        return {};
    }

    if (currentMade->kind == TaskSchedule::Kind::Rule)
    {
        currentMade->kind = TaskSchedule::Kind::Daily; // what is wrong with the rule is said at the rule
    }

    return QString::fromStdString(
        currentMade->problem(base::Time::now())); // name, time and interval are right: what is left is the date
}

QString TimesForm::problem() const
{
    for (const QString& p : { nameProblem(), ruleProblem(), fromProblem(), timeProblem(), dateProblem() })
    {
        if (!p.isEmpty())
        {
            return p;
        }
    }

    return {};
}

std::optional<TaskSchedule> TimesForm::made() const
{
    const QDate day = dayOf(m_date);
    const QTime time = timeOf(m_time);

    const QDate from = dayOf(m_from);
    if (!day.isValid() || (m_kind == Words ? !from.isValid() : m_kind != Every && !time.isValid()))
    {
        return std::nullopt;
    }

    TaskSchedule schedule;
    schedule.name = m_name.trimmed().toStdString();
    schedule.kind = TaskSchedule::Kind(m_kind);

    if (m_kind == Every)
    {
        schedule.everyMinutes = kIntervals[m_interval].minutes;
    }
    else
    {
        schedule.windowMinutes = kWaits[m_wait].minutes;
    }

    if (m_kind == Daily)
    {
        schedule.atMinute = time.hour() * 60 + time.minute();
        schedule.days = m_days;
    }

    if (m_kind == Once)
    {
        schedule.date = local(day, time);
    }
    else
    {
        schedule.until = base::LocalTime::toUtc(local(day.addDays(1))); // the last day is still in
    }

    if (m_kind == Words)
    {
        schedule.rule = RuleTimes::make(m_rule.toStdString(), *RuleTimes::readDay(m_from.toStdString()),
                                        base::Time::now(), schedule.until);
    }

    return schedule;
}

void TimesForm::setRule(const QString& rule)
{
    put(&m_rule, rule);
}

void TimesForm::setFrom(const QString& from)
{
    put(&m_from, from.trimmed());
}

QStringList TimesForm::examples() const
{
    return
    {
        tr("every weekday at 09:00"), tr("every weekday at 09:00 and 17:00"), tr("the last business day at 18:00"),
        tr("the first Monday at 03:00"), tr("every other Friday at 22:00"),
        tr("the 7th and 21st, or the Friday before if it falls on a weekend, at 06:00"),
        tr("the 1st every 3 months at 04:00"), tr("every Sunday at 03:00; the 1st at noon")
    };
}

QString TimesForm::ruleAbout() const
{
    return tr(
        "Say the days in English, then their times: “every Friday at 03:00”, “the 7th and 21st at 9am and 5pm”.\n\n"
        "Days: weekdays, dates, “the first Monday”, “the last business day”, “every other Friday”, “every 3 months”.\n\n"
        "Add “but the 18th in December” for an exception, and “or the Friday before if it falls on a weekend” to move a day. A semicolon starts another rule.\n\n"
        "A business day is Monday to Friday: holidays are not known.");
}

QString TimesForm::fromProblem() const
{
    if (!m_on || m_kind != Words)
    {
        return {};
    }

    const QDate from = dayOf(m_from);
    const QDate today = QDate::currentDate();

    if (!from.isValid())
    {
        return tr("A date like %1").arg(today.toString(Qt::ISODate));
    }

    return std::abs(from.daysTo(today)) > RuleTimes::kMostDaysOff ? tr("At most 366 days away") : QString();
}

QString TimesForm::ruleProblem() const
{
    return m_on && m_kind == Words ? m_ruleProblem : QString();
}

// Which days and what is wrong with them, once for each change: a rule can stand for a year of days.
void TimesForm::look()
{
    m_next.clear();
    m_runs.clear();
    m_ruleProblem =
        m_kind == Words ? QString::fromStdString(fleet::DayRule::parse(m_rule.toStdString()).error()) : QString();

    const auto times =
        m_on && m_kind == Words && m_ruleProblem.isEmpty() && fromProblem().isEmpty() && dateProblem().isEmpty()
            ? made()
            : std::nullopt;
    if (times)
    {
        workOut(*times);
    }

    if (!later() && m_page > 0)
    {
        m_page = 0; // there may be fewer months now
    }

    emit changed();
}

QDateTime TimesForm::shown(base::TimePoint at)
{
    return QtTime::fromStd(at).toLocalTime();
}

void TimesForm::workOut(const TaskSchedule& times)
{
    const auto now = base::Time::now();

    m_ruleProblem = QString::fromStdString(times.rule.problem());

    if (!m_ruleProblem.isEmpty())
    {
        return;
    }

    for (const auto day : times.rule.days())
    {
        addDay(times, day, now);
    }

    for (const auto at : times.upcoming(now, now, kNext))
    {
        m_next << QLocale().toString(shown(at), tr("ddd, MMM d, HH:mm"));
    }

    if (m_next.isEmpty())
    {
        m_ruleProblem = tr("It has no such day before its last day");
    }
}

void TimesForm::addDay(const TaskSchedule& times, RuleTimes::Day day, base::TimePoint now)
{
    for (const auto at : times.rule.startsOn(day))
    {
        if (at > now && at < times.until)
        {
            m_runs[shown(at).date()] << QLocale().toString(shown(at).time(), QStringLiteral("HH:mm"));
        }
    }
}

QDate TimesForm::firstMonth() const
{
    const QDate first = m_runs.isEmpty() ? QDate::currentDate() : m_runs.firstKey();

    return QDate(first.year(), first.month(), 1);
}

bool TimesForm::later() const
{
    return !m_runs.isEmpty() && firstMonth().addMonths(m_page + kMonths) <= m_runs.lastKey();
}

void TimesForm::turn(int by)
{
    if ((by != 1 || !later()) && (by != -1 || !earlier()))
    {
        return;
    }

    m_page += by;
    emit changed();
}

QStringList TimesForm::weekdays() const
{
    QStringList out;

    for (int i = 0; i < 7; ++i)
    {
        out << QLocale().dayName((int(QLocale().firstDayOfWeek()) - 1 + i) % 7 + 1, QLocale::NarrowFormat);
    }

    return out;
}

QVariantList TimesForm::months() const
{
    QVariantList out;

    for (int i = 0; i < kMonths; ++i)
    {
        const QDate first = firstMonth().addMonths(m_page + i);
        QVariantList days;

        for (QDate d = first; d.month() == first.month(); d = d.addDays(1))
        {
            const QStringList at = m_runs.value(d);
            days << QVariantMap
            {
                {
                    "day",
                    d.day()
                },
                {
                    "on",
                    !at.isEmpty()
                },
                {
                    "about",
                    at.isEmpty() ? QString()
                                 : tr("%1: %2").arg(QLocale().toString(d, tr("dddd, MMMM d")),
                                                    at.join(QStringLiteral(", ")))
                }
            };
        }

        out << QVariantMap
        {
            {
                "name",
                QLocale().toString(first, QStringLiteral("MMMM yyyy"))
            },
            {
                "offset",
                (first.dayOfWeek() - int(QLocale().firstDayOfWeek()) + 7) % 7
            },
            {
                "days",
                days
            }
        };
    }

    return out;
}

std::optional<TaskSchedule> TimesForm::schedule() const
{
    return m_on && problem().isEmpty() ? made() : std::nullopt;
}

} // namespace updraft::fleet_ui
