#pragma once
#include "updraft/base/Text.h"

#include <QString>

namespace updraft {

// Qt-side view of base::Text for code that still holds QString; goes away as callers move to std strings.
class QtText {
public:
    static std::string toStd(const QString &s) { return s.toStdString(); }
    static QString fromStd(const std::string &s) { return QString::fromStdString(s); }

    static QString shellQuote(const QString &s) { return fromStd(base::Text::shellQuote(toStd(s))); }
    static QString bytesIec(double bytes) { return fromStd(base::Text::bytesIec(bytes)); }
    static QString bytesSi(qint64 bytes) { return fromStd(base::Text::bytesSi(bytes)); }
};

} // namespace updraft
