// +--------------------------------------------------------------------------------------------------+
// | File:        JsonMap.h                                                                           |
// | Description: A QVariantMap: a JSON object built from {name, value} pairs.                        |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "JsonOps.h"
#include "updraft/base/Json.h"

#include <initializer_list>
#include <string>
#include <utility>

namespace updraft::test
{

// A QVariantMap: a JSON object built from {name, value} pairs.
class JsonMap : public base::Json
{
public:
    JsonMap()
        : base::Json(base::Json::Object{})
    {}

    JsonMap(std::initializer_list<std::pair<std::string, base::Json>> members)
        : base::Json(JsonOps::object(members))
    {}

    JsonMap(const base::Json& j)
        : base::Json(j)
    {}
};

} // namespace updraft::test
