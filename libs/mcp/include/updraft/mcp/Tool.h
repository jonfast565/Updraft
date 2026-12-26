#pragma once
#include "updraft/mcp/Schema.h"

#include <string>
#include <string_view>

namespace updraft::mcp {

// One function a client may call. The hints are what a client shows a person before it lets a model go on; they protect nothing.
struct UPDRAFT_MCP_EXPORT Tool {
    std::string name, title, about;
    Schema takes = Schema::object({}, {});
    bool reads = true;                   // changes nothing
    bool destroys = false;               // takes something away or replaces it
    bool repeatable = false;             // the same call again changes nothing more

    base::Json toJson() const;
    static bool validName(std::string_view name);   // 1 to 64 of a-z, 0-9 and _
};

// What a call came to. `value` is an object; a failure has a sentence the model can act on.
struct UPDRAFT_MCP_EXPORT Outcome {
    base::Json value = base::Json::Object{};
    std::string failure;                 // "" = it was done
    static Outcome failed(std::string why) { return {base::Json::Object{}, std::move(why)}; }
};

} // namespace updraft::mcp
