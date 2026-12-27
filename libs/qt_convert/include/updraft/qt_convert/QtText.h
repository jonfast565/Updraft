#pragma once
#include "updraft/base/Text.h"

#include <QByteArray>
#include <QString>
#include <QStringList>

#include <string_view>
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
        std::vector<std::string> v;
        v.reserve(size_t(l.size()));

        for (const QString& s : l)
        {
            v.push_back(s.toStdString());
        }

        return v;
    }

    static QStringList fromStd(const std::vector<std::string>& v)
    {
        QStringList l;
        l.reserve(qsizetype(v.size()));

        for (const std::string& s : v)
        {
            l << QString::fromStdString(s);
        }

        return l;
    }
};

// QByteArray <-> std byte strings. A view lives only as long as its QByteArray.
class QtBytes
{
public:
    static std::string_view view(const QByteArray& b) { return { b.constData(), size_t(b.size()) }; }

    static QByteArray fromStd(std::string_view s) { return QByteArray(s.data(), qsizetype(s.size())); }

    static QString text(std::string_view s) { return QString::fromUtf8(s.data(), qsizetype(s.size())); }
};

} // namespace updraft

#include <QTextStream>
#include <string>

// Lets std strings from migrated libraries go straight into the apps' text streams (found through QTextStream).
inline QTextStream& operator<<(QTextStream& s, const std::string& text)
{
    return s << QString::fromStdString(text);
}
