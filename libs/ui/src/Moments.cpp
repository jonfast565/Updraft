#include "updraft/ui/Moments.h"

#include <QLocale>

namespace updraft::ui
{

QDateTime Moments::parse(const QString& iso)
{
    const QDateTime time = QDateTime::fromString(iso, Qt::ISODateWithMs);

    return (time.isValid() ? time : QDateTime::fromString(iso, Qt::ISODate)).toLocalTime();
}

QString Moments::ahead(const QDateTime& at)
{
    const QDateTime now = QDateTime::currentDateTime();

    if (at.date() == now.date())
    {
        return tr("today %1").arg(QLocale().toString(at.time(), QLocale::ShortFormat));
    }

    if (now.daysTo(at) >= 0 && now.daysTo(at) < 7)
    {
        return QStringLiteral("%1 %2").arg(QLocale().toString(at, QStringLiteral("ddd")),
                                           QLocale().toString(at.time(), QLocale::ShortFormat));
    }

    return QLocale().toString(at, QLocale::ShortFormat);
}

QString Moments::past(const QDateTime& t)
{
    if (!t.isValid())
    {
        return tr("unknown");
    }

    return t.date() == QDate::currentDate() ? tr("Today %1").arg(QLocale().toString(t.time(), QLocale::ShortFormat))
                                            : QLocale().toString(t, QLocale::ShortFormat);
}

QString Moments::day(const QDate& d)
{
    if (!d.isValid())
    {
        return tr("Unknown day");
    }

    const qint64 away = QDate::currentDate().daysTo(d);

    if (away == 0)
    {
        return tr("Today");
    }

    if (away == -1)
    {
        return tr("Yesterday");
    }

    if (away == 1)
    {
        return tr("Tomorrow");
    }

    return QLocale().toString(d, d.year() == QDate::currentDate().year() ? QStringLiteral("dddd, d MMMM")
                                                                         : QStringLiteral("d MMMM yyyy"));
}

QStringList Moments::daysAhead(const QDate& today)
{
    QStringList days;

    for (int i = 0; i < kDays; ++i)
    {
        days << day(today.addDays(i));
    }

    return days;
}

QTime Moments::time(const QString& typed)
{
    const QTime plain = QTime::fromString(typed.trimmed(), QStringLiteral("H:mm"));

    return plain.isValid() ? plain : QLocale().toTime(typed.trimmed(), QLocale::ShortFormat);
}

QString Moments::problem(const QDateTime& at, const QDateTime& now)
{
    if (!at.isValid())
    {
        return tr("Type a time like 14:30.");
    }

    return at <= now ? tr("Pick a time that is still to come.") : QString();
}

} // namespace updraft::ui
