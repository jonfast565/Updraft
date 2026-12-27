#include "updraft/mcp/Tool.h"

#include <algorithm>

namespace updraft::mcp
{

using base::Json;

bool Tool::validName(std::string_view n)
{
    return !n.empty() && n.size() <= 64 &&
           std::all_of(n.begin(), n.end(),
                       [](char c)
                       {
                           return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_';
                       });
}

Json Tool::toJson() const
{
    Json hints = Json().set("readOnlyHint", reads).set("openWorldHint", false);

    if (!reads)
    {
        hints.set("destructiveHint", destroys).set("idempotentHint", repeatable);
    }

    return Json()
        .set("name", name)
        .set("title", title)
        .set("description", about)
        .set("inputSchema", takes.toJson())
        .set("annotations", std::move(hints));
}

} // namespace updraft::mcp
