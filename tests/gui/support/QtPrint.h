// +--------------------------------------------------------------------------------------------------+
// | File:        QtPrint.h                                                                           |
// | Description: Prints Qt values in the message of a failed comparison.                             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
// Qt values in a failed comparison's message, for the suites built with Qt (updraft_add_qt_test includes it in each).
#include <QByteArray>
#include <QDate>
#include <QDateTime>
#include <QString>
#include <QStringList>
#include <QTime>
#include <QUrl>

#include <ostream>

inline std::ostream& operator<<(std::ostream& os, const QString& s)
{
    return os << '"' << s.toStdString() << '"';
}

inline std::ostream& operator<<(std::ostream& os, const QByteArray& b)
{
    return os << '"' << b.toStdString() << '"';
}

inline std::ostream& operator<<(std::ostream& os, const QStringList& l)
{
    return os << l.join(QStringLiteral(", "));
}

inline std::ostream& operator<<(std::ostream& os, const QTime& t)
{
    return os << t.toString(Qt::ISODateWithMs);
}

inline std::ostream& operator<<(std::ostream& os, const QDate& d)
{
    return os << d.toString(Qt::ISODate);
}

inline std::ostream& operator<<(std::ostream& os, const QDateTime& d)
{
    return os << d.toString(Qt::ISODateWithMs);
}

inline std::ostream& operator<<(std::ostream& os, const QUrl& u)
{
    return os << u.toString();
}
