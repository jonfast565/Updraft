// +--------------------------------------------------------------------------------------------------+
// | File:        QtText.h                                                                            |
// | Description: Qt-side view of base::Text for code that still holds QString; goes away as callers  |
// |              move to std strings.                                                                |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Text.h"

#include <QString>
#include <QStringList>
#include <QTextStream>

#include <string>
#include <vector>

namespace updraft
{

// Qt-side view of base::Text for code that still holds QString; goes away as callers move to std strings.
class QtText
{
public:
    static std::string toStd(const QString& s) { return s.toStdString(); }

    static QString fromStd(const std::string& s) { return QString::fromStdString(s); }

    static QString shellQuote(const QString& s) { return fromStd(base::Text::shellQuote(toStd(s))); }

    static QString bytesIec(double bytes) { return fromStd(base::Text::bytesIec(bytes)); }

    static QString bytesSi(qint64 bytes) { return fromStd(base::Text::bytesSi(bytes)); }

    static std::vector<std::string> toStd(const QStringList& l)
    {
        std::vector<std::string> list;

        list.reserve(size_t(l.size()));

        for (const QString& s : l)
        {
            list.push_back(s.toStdString());
        }

        return list;
    }

    static QStringList fromStd(const std::vector<std::string>& v)
    {
        QStringList texts;

        texts.reserve(qsizetype(v.size()));

        for (const std::string& s : v)
        {
            texts << QString::fromStdString(s);
        }

        return texts;
    }
};

} // namespace updraft

// Lets std strings from migrated libraries go straight into the apps' text streams (found through QTextStream).
inline QTextStream& operator<<(QTextStream& s, const std::string& text)
{
    return s << QString::fromStdString(text);
}
