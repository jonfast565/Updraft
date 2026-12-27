// +--------------------------------------------------------------------------------------------------+
// | File:        Version.h                                                                           |
// | Description: Semantic Version 2.0.0.                                                             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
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
    static int cmpUnsigned(unsigned long long a, unsigned long long b);
    static int compareIdentifiers(const std::string& a, const std::string& b); // -1, 0 or 1
    // The dot-separated identifiers; nullopt when one is not valid.
    static std::optional<std::vector<std::string>> identifiers(std::string_view text, bool isPreRelease);

    int m_major = 0;
    int m_minor = 0;
    int m_patch = 0;
    std::vector<std::string> m_pre;
    std::string m_build;
};

} // namespace updraft::base
