// +--------------------------------------------------------------------------------------------------+
// | File:        Grant.h                                                                             |
// | Description: What lets one package onto machines: signed by a person (right `grant`), once for   |
// |              each package.                                                                       |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Time.h"
#include "updraft/model/Export.h"

#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace updraft
{

// What lets one package onto machines: signed by a person (right `grant`), once for each package. Everything else the
// catalogue says about it is text that may be changed without that person. Its number rises, so that one that was
// withdrawn does not come back.
struct UPDRAFT_MODEL_EXPORT Grant
{
    static constexpr std::size_t kMaxBytes = 16 * 1024;
    static constexpr std::size_t kMaxHosts = 32;
    static constexpr std::size_t kMaxLicenses = 32;
    enum class Kind
    {
        Withdrawn,
        Release,
        System
    }; // System: a package of the operating system's package manager

    struct Vendor
    {
        std::vector<std::string> hosts;    // where a pinned download, and every redirect, may come from (lower case)
        std::vector<std::string> licenses; // accepted for the machines
    };

    std::string package; // its id: the product's name in the policy and in commands
    std::int64_t number = 0;
    base::TimePoint issued{};
    Kind kind = Kind::Withdrawn;
    std::string repo;                         // Release: "owner/name" where releases are on GitHub, else ""
    std::optional<Vendor> vendor;             // Release: a vendor's installer may run; without it only Updraft packages
    std::map<std::string, std::string> names; // System: package manager -> what it calls the package

    std::string dump() const;
    static std::optional<Grant> parse(std::string_view json, std::string* why);
    std::string systemName(std::string_view manager) const; // "" = this manager does not have it

    static bool validId(std::string_view id); // letters, digits, . _ -, starting with a letter or digit, at most 80
    static bool validSystemName(std::string_view name); // plain words only: it goes to a package manager as an argument
    static bool validHost(std::string_view host);
    static const std::vector<std::string>& managers();
};

} // namespace updraft
