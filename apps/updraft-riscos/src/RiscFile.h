// +--------------------------------------------------------------------------------------------------+
// | File:        RiscFile.h                                                                          |
// | Description: Files as FileSwitch has them: with a type beside the bytes.                         |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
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
        std::int64_t moment = 0;  // milliseconds since 1970, 0 = it has no date
        bool locked = false;
        int type = -1; // -1: it has none
    };

    static Kind kind(const std::string& path);
    static std::optional<Entry> about(const std::string& path);          // without its name
    static bool setMoment(const std::string& path, std::int64_t moment); // keeps its type
    static bool unlock(const std::string& path);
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
    static std::int64_t moment(unsigned load, unsigned exec);
};

} // namespace updraft::riscos
