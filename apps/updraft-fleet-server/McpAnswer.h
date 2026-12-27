// +--------------------------------------------------------------------------------------------------+
// | File:        McpAnswer.h                                                                         |
// | Description: Fits an answer to what a model can read at once: a page of a list, only some        |
// |              members, and never more than kMost bytes.                                           |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"

#include <cstddef>
#include <string>

// Fits an answer to what a model can read at once: a page of a list, only some members, and never more than kMost
// bytes. What was left out is always said, so that nobody takes a part for the whole.
class McpAnswer
{
public:
    using Json = updraft::base::Json;
    static constexpr std::size_t kMost = 60'000;

    // `list`: the member that comes in pages, "" = none. `arguments`: limit, offset and fields.
    static Json fit(Json answer, const std::string& list, const Json& arguments);

private:
    static Json page(Json answer, const std::string& list, const Json& arguments);
    static Json only(const Json& entry, const Json& fields);
    static std::size_t weight(const Json& v);
    // Cuts the largest list or text in `v` by about `excess` bytes and says where in *what; false: nothing there can be
    // cut.
    static bool cut(Json* v, std::size_t excess, const std::string& place, Json* what);
};
