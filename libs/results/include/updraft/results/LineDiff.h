// +--------------------------------------------------------------------------------------------------+
// | File:        LineDiff.h                                                                          |
// | Description: What changes from one text to another, line by line.                                |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/results/Export.h"

#include <cstddef>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace updraft::results
{

// What changes from one text to another, line by line.
class UPDRAFT_RESULTS_EXPORT LineDiff
{
public:
    enum class Kind
    {
        Same,
        Removed,
        Added
    };

    struct Line
    {
        Kind kind;
        std::string text;
    };

    // Common beginnings and ends are matched first; a middle of more than kMaxMiddle lines on both sides together is
    // not lined up, only shown as removed and then added, so the time stays bounded.
    static constexpr std::size_t kMaxMiddle = 4000;
    static std::vector<Line> between(std::string_view from, std::string_view to);
    // " same", "-removed", "+added", with all but `context` unchanged lines around a change left out ("…").
    static std::string text(const std::vector<Line>& lines, int context = 3);

private:
    static void addMiddle(std::span<const std::string> from, std::span<const std::string> to, std::vector<Line>* out);
    // Until one side has ended; `fromDone` and `toDone` say how far it came on each.
    static void lineUp(std::span<const std::string> from, std::span<const std::string> to, std::size_t* fromDone,
                       std::size_t* toDone, std::vector<Line>* out);
};

} // namespace updraft::results
