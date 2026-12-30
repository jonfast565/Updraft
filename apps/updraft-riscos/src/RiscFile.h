// +--------------------------------------------------------------------------------------------------+
// | File:        RiscFile.h                                                                          |
// | Description: Files as FileSwitch has them: with a type beside the bytes.                         |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/legacy/Computer.h"

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace updraft::riscos
{

// Files as FileSwitch has them: with a type beside the bytes. Paths and names are the system's own.
class RiscFile
{
public:
    using Kind = legacy::Computer::Kind;

    struct Entry
    {
        std::string name; // "config/jsn"
        bool folder = false;
        std::int64_t size = 0;
        std::int64_t changed = 0; // hundredths of a second, only to compare
    };

    static Kind kind(const std::string& path);
    static bool make(const std::string& path, int type); // an empty file
    static bool setType(const std::string& path, int type);
    static bool makeFolder(const std::string& path); // and those it is in
    static bool remove(const std::string& path);     // a file, or an empty folder
    static bool rename(const std::string& from, const std::string& to);
    static bool copy(const std::string& from, const std::string& to); // with its type and date
    static std::optional<std::vector<Entry>> list(const std::string& folder);
    static std::string real(const std::string& path); // without variables or "^"; "" when it can't be said

    struct Room
    {
        std::int64_t free = -1;
        std::int64_t all = -1;
    };

    static Room room(const std::string& path); // of the disc it is on

private:
    static std::int64_t stamp(unsigned load, unsigned exec);
};

} // namespace updraft::riscos
