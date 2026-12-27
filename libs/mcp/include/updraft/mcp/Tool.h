// +--------------------------------------------------------------------------------------------------+
// | File:        Tool.h                                                                              |
// | Description: One function a client may call.                                                     |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/mcp/Schema.h"

#include <string>
#include <string_view>

namespace updraft::mcp
{

// One function a client may call. The hints are what a client shows a person before it lets a model go on; they protect
// nothing.
struct UPDRAFT_MCP_EXPORT Tool
{
    std::string name;
    std::string title;
    std::string about;
    Schema takes = Schema::object({}, {});
    bool reads = true;       // changes nothing
    bool destroys = false;   // takes something away or replaces it
    bool repeatable = false; // the same call again changes nothing more

    base::Json toJson() const;
    static bool validName(std::string_view name); // 1 to 64 of a-z, 0-9 and _
};

} // namespace updraft::mcp
