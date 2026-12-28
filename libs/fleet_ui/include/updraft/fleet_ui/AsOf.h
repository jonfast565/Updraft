// +--------------------------------------------------------------------------------------------------+
// | File:        AsOf.h                                                                              |
// | Description: What is said over a list that could not be asked for again: from when it is.        |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <QCoreApplication>
#include <QDateTime>
#include <QLocale>

namespace updraft::fleet_ui
{

// What is said over a list that could not be asked for again: from when it is.
class AsOf
{
    Q_DECLARE_TR_FUNCTIONS(AsOf)
public:
    static QString text(const QDateTime& when)
    {
        const QDateTime here = when.toLocalTime();

        return tr("Not updated since %1")
            .arg(QLocale().toString(here, here.date() == QDate::currentDate() ? QStringLiteral("HH:mm")
                                                                              : QStringLiteral("MMM d, HH:mm")));
    }
};

} // namespace updraft::fleet_ui
