// +--------------------------------------------------------------------------------------------------+
// | File:        AdminTerm.h                                                                         |
// | Description: One time for which an account of a computer is (or was) its administrator: who, how |
// |              long, who allowed it, and how it ended.                                             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"
#include "updraft/model/Export.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace updraft
{

// One time for which an account of a computer is (or was) its administrator: who, how long, who allowed it, and how it
// ended. The agent makes it and sends all it remembers ({"type":"admin_terms", machine, "terms":[...]}); server and
// console show it.
struct UPDRAFT_MODEL_EXPORT AdminTerm
{
    static constexpr std::size_t kMost = 32;
    static constexpr std::size_t kMostAdded = 16;
    static constexpr std::size_t kText = 200;
    static constexpr std::int64_t kMostMinutes = 10 * 366 * 24 * 60;
    enum class State
    {
        Running,
        Kept,
        Ended
    }; // Kept: it is over, and the rights could not be taken back yet
    std::string id; // 16 to 32 hex digits
    std::string account;
    // ISO, by the computer's clock
    std::string since;
    std::string until;
    std::int64_t minutes = 0;
    std::string how; // "command" (signed by a person) or "ahead" (allowed beforehand on this computer)
    std::string by;  // who allowed it, with "command"
    std::string why; // the reason that was given, with "ahead"
    State state = State::Running;
    std::string ended;   // when
    std::string end;     // "time", "early" (at the computer), "command", "for-good", "account-gone", "interrupted"
    std::string trouble; // Kept: why, as a refusal code
    std::vector<std::string> added; // administrators at its end that were none before

    // Lengths to choose from, in minutes, up to `most`; that one is among them.
    static std::vector<int> lengths(std::int64_t most);
    static const char* name(State s);
    static bool validId(std::string_view id);
    static std::string line(std::string_view text); // as `by` and `why` take it
    base::Json toJson() const;
    static std::optional<AdminTerm> read(const base::Json& j); // null when any of it is not as it should be
    static std::optional<std::vector<AdminTerm>> readAll(const base::Json& list);
    bool operator==(const AdminTerm&) const = default;

private:
    static bool hasKnownKeys(const base::Json& term); // an object with no other keys, each of the right kind
};

} // namespace updraft
