// +--------------------------------------------------------------------------------------------------+
// | File:        HelpState.h                                                                         |
// | Description: What became of a request, by the fleet server's word: shown, and nothing follows    |
// |              from it.                                                                            |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"
#include "updraft/model/Export.h"

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace updraft
{

// What became of a request, by the fleet server's word: shown, and nothing follows from it.
struct UPDRAFT_MODEL_EXPORT HelpState
{
    static constexpr std::size_t kMost = 20;
    enum class State
    {
        Sent,
        Taken,
        Closed
    };
    std::string id;
    State state = State::Sent;
    std::string at; // since when

    static const char* name(State s);
    static std::optional<State> stateOf(std::string_view name);
    base::Json toJson() const;
    static std::optional<std::vector<HelpState>> read(const base::Json& list);
    static std::string
    seen(const base::Json& list); // a short mark of a list, to tell whether there is news; "" for an empty one
    bool operator==(const HelpState&) const = default;
};

} // namespace updraft
