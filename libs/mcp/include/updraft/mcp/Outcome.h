// +--------------------------------------------------------------------------------------------------+
// | File:        Outcome.h                                                                           |
// | Description: What a call came to.                                                                |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"
#include "updraft/mcp/Export.h"

#include <string>

namespace updraft::mcp
{

// What a call came to. `value` is an object; a failure has a sentence the model can act on.
struct UPDRAFT_MCP_EXPORT Outcome
{
    base::Json value = base::Json::Object{};
    std::string failure; // "" = it was done

    static Outcome failed(std::string why) { return { base::Json::Object{}, std::move(why) }; }
};

} // namespace updraft::mcp
