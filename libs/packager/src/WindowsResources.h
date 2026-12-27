// +--------------------------------------------------------------------------------------------------+
// | File:        WindowsResources.h                                                                  |
// | Description: Finds icons and version information among the resources inside a Windows program.   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
// The resources a Windows program carries: folders three deep, by kind, name and language.

#include "Bytes.h"

#include <cstdint>
#include <optional>
#include <string_view>

namespace updraft::packager
{

class WindowsResources
{
public:
    static constexpr std::uint32_t kIcon = 3;
    static constexpr std::uint32_t kIconGroup = 14;
    static constexpr std::uint32_t kVersion = 16;

    // `optionalHeader` and `sections` are places in the file; `count` sections follow each other.
    WindowsResources(std::string_view file, std::uint64_t optionalHeader, std::uint64_t sections, std::uint32_t count);
    static std::optional<WindowsResources> of(std::string_view program); // nothing for what is no Windows program

    // The first of this kind, or the one with this number, in its first language; empty when there is none.
    std::string_view block(std::uint32_t kind, std::optional<std::uint32_t> name = {}) const;

private:
    std::uint64_t placeOf(std::uint32_t address) const; // in the file; past its end when no section holds the address

    Bytes m_file;
    std::uint64_t m_sections;
    std::uint64_t m_root;
    std::uint32_t m_count;
};

} // namespace updraft::packager
