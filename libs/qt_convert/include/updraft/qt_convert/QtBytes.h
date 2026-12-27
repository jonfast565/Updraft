// +--------------------------------------------------------------------------------------------------+
// | File:        QtBytes.h                                                                           |
// | Description: QByteArray <-> std byte strings.                                                    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <QByteArray>
#include <QString>

#include <string_view>

namespace updraft
{

// QByteArray <-> std byte strings. A view lives only as long as its QByteArray.
class QtBytes
{
public:
    static std::string_view view(const QByteArray& b) { return { b.constData(), size_t(b.size()) }; }

    static QByteArray fromStd(std::string_view s) { return QByteArray(s.data(), qsizetype(s.size())); }

    static QString text(std::string_view s) { return QString::fromUtf8(s.data(), qsizetype(s.size())); }
};

} // namespace updraft
