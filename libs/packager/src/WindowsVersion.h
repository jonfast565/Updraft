#pragma once
// The version information a Windows program carries in its resources.

#include "Bytes.h"

#include <cstdint>
#include <string>
#include <string_view>

namespace updraft::packager {

class WindowsVersion {
public:
    std::string name, version, company;

    // `optionalHeader` and `sections` are places in the file; `count` sections follow each other.
    static WindowsVersion read(std::string_view file, std::uint64_t optionalHeader, std::uint64_t sections, std::uint32_t count);

private:
    WindowsVersion(std::string_view file, std::uint64_t sections, std::uint32_t count) : m_file(file), m_sections(sections), m_count(count) {}
    std::uint64_t placeOf(std::uint32_t address) const;   // in the file; past its end when no section holds the address
    std::string_view block(std::uint32_t resources) const;
    void parse(std::string_view block);
    static std::string text(std::string_view block, std::u16string_view key);

    Bytes m_file;
    std::uint64_t m_sections;
    std::uint32_t m_count;
};

} // namespace updraft::packager
