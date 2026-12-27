// +--------------------------------------------------------------------------------------------------+
// | File:        Moments.h                                                                           |
// | Description: Times as people say them, and the times an install can be put off to.               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/ui/Export.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QStringList>

namespace updraft::ui
{

// Times as people say them, and the times an install can be put off to.
class UPDRAFT_UI_EXPORT Moments
{
    Q_DECLARE_TR_FUNCTIONS(updraft::ui::Moments)
public:
    static constexpr int kDays = 30;            // how far ahead an install can be put off here
    static QDateTime parse(const QString& iso); // local, invalid when it is none
    static QString ahead(const QDateTime& at);  // "today 14:00", "Sat 02:00", a short date and time beyond a week
    static QString past(const QDateTime& t);    // "Today 14:00", else a short date and time
    static QString day(const QDate& d);         // "Today", "Yesterday", "Tomorrow", "Friday, 18 December"
    static QStringList daysAhead(const QDate& today);
    static QTime time(const QString& typed); // "14:30", or as this system writes it; invalid when it is none
    static QString problem(const QDateTime& at, const QDateTime& now); // "" when an install can be put off to then
};

} // namespace updraft::ui
