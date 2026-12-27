// +--------------------------------------------------------------------------------------------------+
// | File:        OwnFile.h                                                                           |
// | Description: Finding and reading the files of an owner's list.                                   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/bundle/Export.h"

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace updraft::bundle
{

// Finding and reading the files of an owner's list. The agent may be root while a folder in the list belongs to
// somebody else, so what is opened must be an ordinary file itself: never a link to another one, symbolic or hard.
class UPDRAFT_BUNDLE_EXPORT OwnFile
{
public:
    struct UPDRAFT_BUNDLE_EXPORT Tail
    {
        std::string data;
        std::int64_t size = 0; // of the whole file
        bool ok = false;
    };

    // An absolute path; * and ? may stand in its last part only.
    static bool validPattern(const std::string& pattern);
    // The files a pattern names, the newest first; none under the folder `never`.
    static std::vector<std::string> find(const std::string& pattern, const std::string& never);
    // The last `max` bytes (a log's newest lines).
    static Tail tail(const std::string& path, std::int64_t max);
    // Whether a folder is `never` or in it, whatever links lead there.
    static bool under(const std::string& dir, const std::string& never);
};

} // namespace updraft::bundle
