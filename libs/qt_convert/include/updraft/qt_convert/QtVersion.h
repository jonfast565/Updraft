// +--------------------------------------------------------------------------------------------------+
// | File:        QtVersion.h                                                                         |
// | Description: base::Version in Qt spellings, for widgets (the logic lives there).                 |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Version.h"
#include "updraft/qt_convert/Export.h"

#include <QString>
#include <QStringList>

#include <optional>

namespace updraft
{

// base::Version in Qt spellings, for widgets (the logic lives there).
class UPDRAFT_QT_CONVERT_EXPORT QtVersion
{
public:
    QtVersion() = default;
    QtVersion(int major, int minor, int patch, QStringList pre = {}, QString build = {});

    static std::optional<QtVersion> parse(QStringView text);

    static std::optional<QtVersion> parse(const QString& text) { return parse(QStringView(text)); }

    int major() const { return m_v.major(); }

    int minor() const { return m_v.minor(); }

    int patch() const { return m_v.patch(); }

    QStringList preRelease() const;

    QString build() const { return QString::fromStdString(m_v.build()); }

    bool isPreRelease() const { return m_v.isPreRelease(); }

    QString toString() const { return QString::fromStdString(m_v.toString()); }

    QtVersion withoutBuild() const { return QtVersion(m_v.withoutBuild()); }

    const base::Version& std() const { return m_v; }

    static int compare(const QtVersion& a, const QtVersion& b) { return base::Version::compare(a.m_v, b.m_v); }

    friend bool operator==(const QtVersion& a, const QtVersion& b) { return compare(a, b) == 0; }

    friend bool operator!=(const QtVersion& a, const QtVersion& b) { return compare(a, b) != 0; }

    friend bool operator<(const QtVersion& a, const QtVersion& b) { return compare(a, b) < 0; }

    friend bool operator<=(const QtVersion& a, const QtVersion& b) { return compare(a, b) <= 0; }

    friend bool operator>(const QtVersion& a, const QtVersion& b) { return compare(a, b) > 0; }

    friend bool operator>=(const QtVersion& a, const QtVersion& b) { return compare(a, b) >= 0; }

    QtVersion(base::Version v)
        : m_v(std::move(v))
    {} // implicit: std code hands base::Version to Qt callers

private:
    base::Version m_v;
};

} // namespace updraft
