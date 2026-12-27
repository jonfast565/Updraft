#pragma once
#include "updraft/base/Export.h"

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace updraft::base
{

// Semantic Version 2.0.0. A leading 'v' is accepted on parse ("v1.2.3"). Std-only.
class UPDRAFT_BASE_EXPORT Version
{
public:
    Version() = default;

    Version(int major, int minor, int patch, std::vector<std::string> pre = {}, std::string build = {})
        : m_major(major),
          m_minor(minor),
          m_patch(patch),
          m_pre(std::move(pre)),
          m_build(std::move(build))
    {}

    // Surrounding whitespace is ignored; nullopt when it is not a valid version or a number overflows int.
    static std::optional<Version> parse(std::string_view text);

    int major() const { return m_major; }

    int minor() const { return m_minor; }

    int patch() const { return m_patch; }

    const std::vector<std::string>& preRelease() const { return m_pre; }

    const std::string& build() const { return m_build; }

    bool isPreRelease() const { return !m_pre.empty(); }

    std::string toString() const;

    Version withoutBuild() const { return Version(m_major, m_minor, m_patch, m_pre); }

    // Precedence per semver spec section 11; build metadata is ignored. Negative, zero or positive.
    static int compare(const Version& a, const Version& b);

    friend bool operator==(const Version& a, const Version& b) { return compare(a, b) == 0; }

    friend bool operator!=(const Version& a, const Version& b) { return compare(a, b) != 0; }

    friend bool operator<(const Version& a, const Version& b) { return compare(a, b) < 0; }

    friend bool operator<=(const Version& a, const Version& b) { return compare(a, b) <= 0; }

    friend bool operator>(const Version& a, const Version& b) { return compare(a, b) > 0; }

    friend bool operator>=(const Version& a, const Version& b) { return compare(a, b) >= 0; }

private:
    int m_major = 0;
    int m_minor = 0;
    int m_patch = 0;
    std::vector<std::string> m_pre;
    std::string m_build;
};

// Space- or comma-separated comparators, all of which must hold (AND): ">=1.0.0 <2.0.0", "=1.4.2", "*" (any).
// An empty string means any.
class UPDRAFT_BASE_EXPORT VersionRange
{
public:
    static std::optional<VersionRange> parse(std::string_view text);
    bool contains(const Version& v) const;

    const std::string& toString() const { return m_text; }

private:
    enum class Op
    {
        Eq,
        Lt,
        Le,
        Gt,
        Ge
    };

    struct Comparator
    {
        Op op;
        Version v;
    };

    std::vector<Comparator> m_comparators;
    std::string m_text;
};

} // namespace updraft::base
