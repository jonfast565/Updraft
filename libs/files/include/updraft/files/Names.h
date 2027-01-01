// +--------------------------------------------------------------------------------------------------+
// | File:        Names.h                                                                             |
// | Description: Names and paths from the other side of a connection: only what is plain is taken,   |
// |              and nothing is made to fit.                                                         |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/files/Export.h"

#include <string>
#include <string_view>
#include <vector>

namespace updraft::files
{

// Names and paths from the other side of a connection: only what is plain is taken, and nothing is made to fit.
class UPDRAFT_FILES_EXPORT Names
{
public:
    static constexpr std::size_t kName = 1020; // bytes
    static constexpr std::size_t kPath = 4096;

    static constexpr std::string_view kWrapped = ".bin"; // a classic Mac file with both its forks (MacBinary)

    static bool part(std::string_view name);        // one name: no separator, no "..", nothing invisible
    static bool absolute(std::string_view path);    // "/a/b", "C:/a"; a root, too
    static bool relative(std::string_view path);    // "a/b"
    static bool windowsPart(std::string_view name); // one that Windows takes as it is: no NUL, no "a:b", no "a."

    static std::string join(const std::string& folder, std::string_view name);
    static std::string folderOf(const std::string& path); // "" for a root
    static std::string last(const std::string& path);

    // Whether one is the other or is in it. Letters count as equal whatever their case, so that two that may be the
    // same never pass for different ones.
    static bool touch(const std::string& a, const std::string& b);
    static bool holds(const std::string& folder, const std::string& path);

    static bool before(std::string_view a, std::string_view b); // of two folded ones: "a9" before "a10"
    static std::string folded(const std::string& path);         // the same for two that touch() takes for one

    // A name for this computer's own disk, from one that another computer gave: what can't be is "_".
    static std::string tame(std::string_view name);

private:
    static bool drive(std::string_view path); // "C:/"
    static bool parts(std::string_view path);
};

} // namespace updraft::files
