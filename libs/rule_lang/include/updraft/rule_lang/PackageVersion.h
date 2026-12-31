// +--------------------------------------------------------------------------------------------------+
// | File:        PackageVersion.h                                                                    |
// | Description: The order of OS package versions, as dpkg and rpm define it: "1.10-1" is newer than |
// |              "1.9-3", "2.0~rc1" older than "2.0".                                                |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/rule_lang/Export.h"

#include <optional>
#include <string>
#include <string_view>

namespace updraft::fleet
{

// The order of OS package versions, as dpkg and rpm define it: "1.10-1" is newer than "1.9-3", "2.0~rc1" older than
// "2.0". Everything that is not clearly one version (two installed copies read as one text, say) has no order.
class UPDRAFT_RULE_LANG_EXPORT PackageVersion
{
public:
    enum class Scheme
    {
        Debian,
        Rpm
    };
    static constexpr std::size_t kMaxLength = 120;

    // The order a package manager uses ("apt", "dnf", "yum", "zypper"); nullopt for the others.
    static std::optional<Scheme> schemeFor(std::string_view packageManager);
    static bool valid(Scheme s, std::string_view version);

    static bool validAnywhere(std::string_view version)
    {
        return valid(Scheme::Debian, version) || valid(Scheme::Rpm, version);
    }

    // <0, 0 or >0; nullopt when either is not a version in that scheme.
    static std::optional<int> compare(Scheme s, std::string_view a, std::string_view b);
};

} // namespace updraft::fleet
