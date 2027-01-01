// +--------------------------------------------------------------------------------------------------+
// | File:        FileLine.h                                                                          |
// | Description: A file operation as the window of an old client shows it to everybody there: names  |
// |              without their folders.                                                              |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/files/FileBook.h"
#include "updraft/legacy/Export.h"
#include "updraft/legacy/Host.h"

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace updraft::legacy
{

// A file operation as the window of an old client shows it to everybody there: names without their folders. And the
// way from the window to the client that works, which may be another program: two small files in the client's folder.
struct UPDRAFT_LEGACY_EXPORT FileLine
{
    static constexpr std::size_t kMost = 99;     // in the list
    static constexpr std::uint64_t kSession = 0; // instead of a number: somebody has the files open, and Stop ends it
    static constexpr const char* kList = "files.ini";
    static constexpr const char* kWishes = "files.ask";

    enum class Wish
    {
        Stop,
        Pause,
        Resume
    };

    struct Wished
    {
        Wish wish = Wish::Stop;
        std::uint64_t number = 0;
    };

    std::uint64_t number = 0;
    std::string text;  // "Receiving report.pdf from Anna"
    std::string state; // "Running, 45%"
    int percent = -1;  // -1: not known
    bool over = false;
    bool failed = false;
    bool paused = false;

    static std::string said(const files::FileBook::Row& row); // the text
    static FileLine of(const files::FileBook::Row& row);

    static FileLine session(const std::string& by);

    static std::string ini(const std::vector<FileLine>& all);
    static std::vector<FileLine> read(std::string_view ini);

    static std::string line(Wished wished);                                                  // of kWishes
    static bool ask(Host& host, const std::string& folder, Wished wished, std::string* why); // the window
    static std::vector<Wished> wishes(Host& host, const std::string& folder); // the client, which takes them
    static const char* name(Wish wish);

private:
    static std::string stateOf(const files::FileBook::Row& row, int percent);
};

} // namespace updraft::legacy
