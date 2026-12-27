// +--------------------------------------------------------------------------------------------------+
// | File:        Script.h                                                                            |
// | Description: A script carried inside the signed command: the signature covers the body, so       |
// |              nothing is fetched or trusted separately.                                           |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"
#include "updraft/fleet/Export.h"
#include "updraft/fleet/ScriptCheck.h"

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace updraft::fleet
{

// A script carried inside the signed command: the signature covers the body, so nothing is fetched or trusted
// separately.
struct UPDRAFT_FLEET_EXPORT Script
{
    static constexpr std::size_t kMaxBody = 48 * 1024;
    static constexpr std::size_t kMaxArgs = 32;
    static constexpr std::size_t kMaxChecks = 16;
    static constexpr int kDefaultTimeoutSec = 30 * 60;
    static constexpr int kMaxTimeoutSec = 240 * 60;
    std::string interpreter; // one of Script::interpreters()
    std::string body;
    std::vector<std::string> args;
    int timeoutSec = kDefaultTimeoutSec;
    std::vector<ScriptCheck> checks;

    static const std::vector<std::string>& interpreters(); // the ids of ScriptLanguages
    static std::string kindName(ScriptCheck::Kind k);
    static std::optional<ScriptCheck::Kind> kindFromName(std::string_view name);
    // The "script" object of a command, every part checked; false and *why for one bad part.
    static bool read(const base::Json& o, Script* out, std::string* why);
    static base::Json toJson(const Script& s);
};

} // namespace updraft::fleet
