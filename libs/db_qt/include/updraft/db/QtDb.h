// +--------------------------------------------------------------------------------------------------+
// | File:        QtDb.h                                                                              |
// | Description: QString <-> db values for code that still holds Qt strings; goes away as callers    |
// |              move to std strings.                                                                |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/db/Row.h"

#include <QString>

namespace updraft
{

// QString <-> db values for code that still holds Qt strings; goes away as callers move to std strings.
class QtDb
{
public:
    static db::Value text(const QString& s) { return s.toStdString(); }

    static db::Value textOrNull(const QString& s) { return s.isEmpty() ? db::Value{} : db::Value(s.toStdString()); }

    static db::Value num(qint64 n) { return std::int64_t(n); }

    static QString str(const db::Row& r, std::size_t i) { return QString::fromStdString(r.text(i)); }
};

} // namespace updraft
