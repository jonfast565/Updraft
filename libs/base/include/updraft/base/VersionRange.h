// +--------------------------------------------------------------------------------------------------+
// | File:        VersionRange.h                                                                      |
// | Description: Space- or comma-separated comparators, all of which must hold (AND): ">=1.0.0       |
// |              <2.0.0", "=1.4.2", "*" (any).                                                       |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Export.h"
#include "updraft/base/Version.h"

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace updraft::base
{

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
