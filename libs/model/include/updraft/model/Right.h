// +--------------------------------------------------------------------------------------------------+
// | File:        Right.h                                                                             |
// | Description: What an account may be allowed to do, by name.                                      |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/model/Export.h"

#include <string>
#include <string_view>
#include <vector>

namespace updraft
{

// What an account may be allowed to do, by name. The actions of commands are "command:<action>"; fleet::Rights has
// their table.
class UPDRAFT_MODEL_EXPORT Right
{
public:
    static constexpr const char* kPolicy = "policy";
    static constexpr const char* kSoftware = "software";
    static constexpr const char* kSettings = "settings";
    static constexpr const char* kRelease = "release";
    static constexpr const char* kGrant = "grant";
    static constexpr const char* kEnroll = "enroll";
    static constexpr const char* kProtectedSettings = "protected-settings";
    static constexpr const char* kUnlimitedTime =
        "unlimited-time"; // sessions and rights for longer than the usual limits
    static constexpr const char* kActivation = "activation";
    static bool wellFormed(std::string_view right); // one this version does not know may be too
    static bool known(std::string_view right);      // one of those above; commands are fleet::Rights' to know

    static std::string forCommand(std::string_view action) { return "command:" + std::string(action); }

    // Why an account of that kind can't hold these rights together; "" = it can. Rights unknown here are left alone:
    // they grant nothing.
    static std::string serviceProblem(const std::vector<std::string>& rights);
    static std::string personProblem(const std::vector<std::string>& rights);
    static std::string automationProblem(const std::vector<std::string>& rights); // here an unknown one is refused, too
    static bool
    automatic(std::string_view right); // one that automation can hold: a command that fleet::Rights marks for it
};

} // namespace updraft
