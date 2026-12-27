// +--------------------------------------------------------------------------------------------------+
// | File:        FleetAdvice.h                                                                       |
// | Description: Which of the fleet's rules a computer fails, for whoever sits at it: only those an  |
// |              administrator chose to show, each with what to do about it.                         |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"
#include "updraft/model/Export.h"

#include <cstddef>
#include <optional>
#include <string>
#include <vector>

namespace updraft
{

// Which of the fleet's rules a computer fails, for whoever sits at it: only those an administrator chose to show, each
// with what to do about it. It comes with the answer to a report, so it is the server's word and signed by nobody: a
// few plain lines, never a link or anything that does something. Server, agents and old clients share it.
struct UPDRAFT_MODEL_EXPORT FleetAdvice
{
    static constexpr std::size_t kMost = 20;
    static constexpr std::size_t kMaxTitle = 120; // characters
    static constexpr std::size_t kMaxText = 200;

    struct Item
    {
        // text may be empty
        std::string title;
        std::string text;
        bool operator==(const Item&) const = default;
    };

    std::vector<Item> items;

    static std::string line(const std::string& title);              // a rule's title as one that is taken here
    static bool validText(const std::string& text);                 // what to do: one line, nothing that is not shown
    base::Json toJson() const;                                      // [{"title", "text"}]
    static std::optional<FleetAdvice> read(const base::Json& list); // null when any of it is not as it should be
    bool operator==(const FleetAdvice&) const = default;

    static bool oneLine(const std::string& s, std::size_t most);
};

} // namespace updraft
