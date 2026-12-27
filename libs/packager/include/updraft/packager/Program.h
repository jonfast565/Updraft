// +--------------------------------------------------------------------------------------------------+
// | File:        Program.h                                                                           |
// | Description: What the header of a program file says: the system and processors it is made for,   |
// |              and (Windows) its version information.                                              |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/packager/Export.h"

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace updraft::packager
{

// What the header of a program file says: the system and processors it is made for, and (Windows) its version
// information.
struct UPDRAFT_PACKAGER_EXPORT Program
{
    std::string os;                 // windows, macos or linux
    std::vector<std::string> archs; // x64, arm64, x86, ppc
    bool windowed =
        false; // it opens windows, as far as it says: a Windows program that is not for the console, an AppImage
    std::string name;
    std::string version;
    std::string company;

    // Nothing for anything that is not a program: a library, a damaged file, a document.
    static std::optional<Program> read(const std::string& path);
    static std::optional<Program> parse(std::string_view file);

    bool runsOn(std::string_view arch) const;

private:
    static std::optional<Program> windows(std::string_view file);
    static std::optional<Program> linux(std::string_view file);
    static std::optional<Program> mac(std::string_view file);
    static std::optional<Program> macPart(std::string_view file);

    static std::string archOf(const std::map<std::uint32_t, std::string>& known, std::optional<std::uint32_t> number);
};

} // namespace updraft::packager
