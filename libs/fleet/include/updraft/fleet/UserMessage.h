// +--------------------------------------------------------------------------------------------------+
// | File:        UserMessage.h                                                                       |
// | Description: What a publisher tells the people at the machines.                                  |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"
#include "updraft/fleet/Export.h"

#include <cstddef>
#include <string>
#include <string_view>

namespace updraft::fleet
{

// What a publisher tells the people at the machines. Plain text: it holds no link and no markup, and who it is from is
// told by its signature, never by the text.
struct UPDRAFT_FLEET_EXPORT UserMessage
{
    static constexpr std::size_t kMaxTitle = 80; // UTF-16 units, as a form counts them
    static constexpr std::size_t kMaxText = 500;
    std::string title;
    std::string text;    // may have line breaks
    bool urgent = false; // a window that stays until it is closed, not only a notification

    static std::string titleProblem(std::string_view title); // for a person to read; "" = fine
    static std::string textProblem(std::string_view text);
    static bool read(const base::Json& o, UserMessage* out, std::string* why);
    static base::Json toJson(const UserMessage& m);
    friend bool operator==(const UserMessage&, const UserMessage&) = default;
};

} // namespace updraft::fleet
