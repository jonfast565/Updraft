// +--------------------------------------------------------------------------------------------------+
// | File:        Rec.h                                                                               |
// | Description: Reads the rows of the state database into its product, download and job records.    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/db/Row.h"
#include "updraft/state/DownloadRecord.h"
#include "updraft/state/JobRecord.h"
#include "updraft/state/ProductRecord.h"

namespace updraft
{

class Rec
{
public:
    static std::optional<base::TimePoint> time(const db::Row& r, std::size_t i)
    {
        return base::Time::parseIso(r.text(i));
    }

public:
    static ProductRecord product(const db::Row& r)
    {
        return { r.text(0), r.text(1), r.text(2), r.text(3), r.text(4), r.text(5), time(r, 6) };
    }

    static DownloadRecord download(const db::Row& r);

    static JobRecord job(const db::Row& r);
};

} // namespace updraft
