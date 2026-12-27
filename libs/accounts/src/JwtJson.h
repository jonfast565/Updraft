// +--------------------------------------------------------------------------------------------------+
// | File:        JwtJson.h                                                                           |
// | Description: Shallow parsing limits and list lookup for the JSON in sign-in tokens and key sets. |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"

#include <algorithm>

namespace updraft::accounts
{

class JwtJson
{
public:
    static constexpr base::JsonParseOptions kShallow
    {
        12,
        true
    };

    static bool contains(const base::Json& list, std::string_view v)
    {
        const auto hasAsString = [&](const base::Json& e)
        {
            return e.asString() == v;
        };

        return std::any_of(list.array().begin(), list.array().end(), hasAsString);
    }
};

} // namespace updraft::accounts
