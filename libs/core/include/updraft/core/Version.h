#pragma once
#include "updraft/core/Export.h"
#include <QString>
#include <QStringList>
#include <optional>
#include <vector>

namespace updraft {

// Semantic Version 2.0.0. A leading 'v' is accepted on parse ("v1.2.3").
class UPDRAFT_CORE_EXPORT Version {
public:
    Version() = default;
    Version(int major, int minor, int patch, QStringList pre = {}, QString build = {});

    static std::optional<Version> parse(QStringView text);
    static std::optional<Version> parse(const QString &text) { return parse(QStringView(text)); }

    int major() const { return m_major; }
    int minor() const { return m_minor; }
    int patch() const { return m_patch; }
    const QStringList &preRelease() const { return m_pre; }
    const QString &build() const { return m_build; }
    bool isPreRelease() const { return !m_pre.isEmpty(); }

    QString toString() const;
    Version withoutBuild() const { return Version(m_major, m_minor, m_patch, m_pre); }

    // Precedence per semver spec section 11; build metadata is ignored.
    static int compare(const Version &a, const Version &b);
    friend bool operator==(const Version &a, const Version &b) { return compare(a, b) == 0; }
    friend bool operator!=(const Version &a, const Version &b) { return compare(a, b) != 0; }
    friend bool operator<(const Version &a, const Version &b) { return compare(a, b) < 0; }
    friend bool operator<=(const Version &a, const Version &b) { return compare(a, b) <= 0; }
    friend bool operator>(const Version &a, const Version &b) { return compare(a, b) > 0; }
    friend bool operator>=(const Version &a, const Version &b) { return compare(a, b) >= 0; }

private:
    int m_major = 0;
    int m_minor = 0;
    int m_patch = 0;
    QStringList m_pre;
    QString m_build;
};

// Space- or comma-separated comparators, all of which must hold (AND):
//   ">=1.0.0 <2.0.0", "=1.4.2", "*" (any). An empty string means any.
class UPDRAFT_CORE_EXPORT VersionRange {
public:
    static std::optional<VersionRange> parse(QStringView text);
    bool contains(const Version &v) const;
    QString toString() const { return m_text; }

private:
    enum class Op { Eq, Lt, Le, Gt, Ge };
    struct Comparator { Op op; Version v; };
    std::vector<Comparator> m_comparators;
    QString m_text;
};

} // namespace updraft
