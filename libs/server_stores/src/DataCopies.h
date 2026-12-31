// +--------------------------------------------------------------------------------------------------+
// | File:        DataCopies.h                                                                        |
// | Description: A copy of the server's SQLite file from before another version of the server first  |
// |              opens it: <file>.before-<version>, the last two of them.                            |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <string>
#include <vector>

// A copy of the server's SQLite file from before another version of the server first opens it: <file>.before-<version>,
// the last two of them. Nothing puts one back by itself: what machines reported since would be lost. An older server
// can work with the file as it is, because tables only ever gain columns (docs/self-update.md).
class DataCopies
{
public:
    static constexpr std::size_t kKept = 2;
    // Before the file is opened. "" or why there is no copy; the server starts all the same, and tries again the next
    // time.
    static std::string before(const std::string& file, const std::string& version);
    static std::vector<std::string> all(const std::string& file); // newest first

    static std::string noteFile(const std::string& file)
    {
        return file + ".version";
    } // the version that opened it last

private:
    static std::string copy(const std::string& file, const std::string& to);
};
