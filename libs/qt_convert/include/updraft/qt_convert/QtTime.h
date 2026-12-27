// +--------------------------------------------------------------------------------------------------+
// | File:        QtTime.h                                                                            |
// | Description: QDateTime <-> base::TimePoint for code that still holds Qt times; goes away as      |
// |              callers move to base::Time.                                                         |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Time.h"

#include <QDateTime>

#include <optional>

namespace updraft
{

// QDateTime <-> base::TimePoint for code that still holds Qt times; goes away as callers move to base::Time.
class QtTime
{
public:
    static base::TimePoint toStd(const QDateTime& t)
    {
        return base::TimePoint(std::chrono::milliseconds(t.toMSecsSinceEpoch()));
    }

    // A local-time QDateTime for the same instant (what QDateTime::currentDateTime() and the old parsers produced).
    static QDateTime fromStd(base::TimePoint t) { return QDateTime::fromMSecsSinceEpoch(t.time_since_epoch().count()); }

    static std::optional<QDateTime> fromStd(const std::optional<base::TimePoint>& t)
    {
        return t ? std::optional<QDateTime>(fromStd(*t)) : std::nullopt;
    }
};

} // namespace updraft
