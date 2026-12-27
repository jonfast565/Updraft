// +--------------------------------------------------------------------------------------------------+
// | File:        ResultFile.h                                                                        |
// | Description: The results as text, CSV or JSON, written piece by piece so that the output of many |
// |              machines never has to fit in memory.                                                |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/results/IgnoreRules.h"
#include "updraft/results/ValueTable.h"

#include <functional>
#include <string>

namespace updraft::results
{

// The results as text, CSV or JSON, written piece by piece so that the output of many machines never has to fit in
// memory.
class UPDRAFT_RESULTS_EXPORT ResultFile
{
public:
    enum class Format
    {
        Text,
        Csv,
        Json
    };
    static constexpr int kJsonVersion = 1;
    using Sink = std::function<bool(std::string_view)>; // false stops (the disk is full, the pipe is closed)

    struct Options
    {
        Format format = Format::Text;
        bool grouped = false;           // Text: groups of equal output, else machine by machine
        bool raw = false;               // Text and CSV: keep control characters (escape sequences reach the terminal)
        IgnoreRules ignore;             // grouped: what does not count as a difference
        std::vector<std::size_t> which; // the rows to write; empty = all
        std::string generated;          // the time to write into it (ISO); "" = now
    };

    static std::optional<Format> formatFromName(std::string_view name);
    static bool write(const Report& r, const TextStore& texts, const Options& o, const Sink& sink);
    // To a file only its owner can read, in place of the one there; false with a reason.
    static bool save(const std::string& path, const Report& r, const TextStore& texts, const Options& o,
                     std::string* why);
    // One CSV field: quoted, and with a ' before anything a spreadsheet would take for a formula.
    static std::string csvField(std::string_view s);
    static std::string summaryText(const Report& r, int ring = -1); // the lines at the top of the text form
    static std::string duration(std::int64_t seconds);              // "under 1 s", "2 min 5 s"

private:
    class Writer;
};

} // namespace updraft::results
