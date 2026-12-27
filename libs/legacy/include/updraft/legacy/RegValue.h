// +--------------------------------------------------------------------------------------------------+
// | File:        RegValue.h                                                                          |
// | Description: A registry value as Windows keeps it: nothing is lost when it is put back.          |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/legacy/Export.h"

#include <cstdint>
#include <string>

namespace updraft::legacy
{

// A registry value as Windows keeps it: nothing is lost when it is put back.
struct UPDRAFT_LEGACY_EXPORT RegValue
{
    static constexpr std::uint32_t kText = 1;
    static constexpr std::uint32_t kExpand = 2;
    static constexpr std::uint32_t kBinary = 3;
    static constexpr std::uint32_t kDword = 4;
    static constexpr std::uint32_t kQword = 11;
    std::uint32_t type = kText;
    std::string bytes; // text ends with a zero byte and is in the system's own characters

    static RegValue number(std::uint64_t n, bool wide);
    static RegValue text(std::string s, bool expand = false);
    std::string shown() const; // as a script reads it
    bool operator==(const RegValue&) const = default;
};

} // namespace updraft::legacy
