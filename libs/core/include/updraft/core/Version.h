#pragma once
#include "updraft/base/Version.h"
#include "updraft/core/Export.h"

#include <QString>
#include <QStringList>
#include <optional>

namespace updraft {

// Qt-facing view of base::Version (the logic lives there). Goes away as callers move to std strings.
class UPDRAFT_CORE_EXPORT Version {
public:
    Version() = default;
    Version(int major, int minor, int patch, QStringList pre = {}, QString build = {});

    static std::optional<Version> parse(QStringView text);
    static std::optional<Version> parse(const QString &text) { return parse(QStringView(text)); }

    int major() const { return m_v.major(); }
    int minor() const { return m_v.minor(); }
    int patch() const { return m_v.patch(); }
    QStringList preRelease() const;
    QString build() const { return QString::fromStdString(m_v.build()); }
    bool isPreRelease() const { return m_v.isPreRelease(); }

    QString toString() const { return QString::fromStdString(m_v.toString()); }
    Version withoutBuild() const { return Version(m_v.withoutBuild()); }
    const base::Version &std() const { return m_v; }

    static int compare(const Version &a, const Version &b) { return base::Version::compare(a.m_v, b.m_v); }
    friend bool operator==(const Version &a, const Version &b) { return compare(a, b) == 0; }
    friend bool operator!=(const Version &a, const Version &b) { return compare(a, b) != 0; }
    friend bool operator<(const Version &a, const Version &b) { return compare(a, b) < 0; }
    friend bool operator<=(const Version &a, const Version &b) { return compare(a, b) <= 0; }
    friend bool operator>(const Version &a, const Version &b) { return compare(a, b) > 0; }
    friend bool operator>=(const Version &a, const Version &b) { return compare(a, b) >= 0; }

    Version(base::Version v) : m_v(std::move(v)) {}   // implicit: std code hands base::Version to Qt callers

private:
    base::Version m_v;
};

// See base::VersionRange.
class UPDRAFT_CORE_EXPORT VersionRange {
public:
    VersionRange() = default;   // any version
    static std::optional<VersionRange> parse(QStringView text);
    bool contains(const Version &v) const { return m_r.contains(v.std()); }
    QString toString() const { return QString::fromStdString(m_r.toString()); }
    VersionRange(base::VersionRange r) : m_r(std::move(r)) {}
    const base::VersionRange &std() const { return m_r; }

private:
    base::VersionRange m_r;
};

} // namespace updraft
