// +--------------------------------------------------------------------------------------------------+
// | File:        JsonOps.h                                                                           |
// | Description: Short ways to build JSON objects and arrays in the suites.                          |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "JsonParseError.h"
#include "updraft/base/Json.h"

#include <initializer_list>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

// base::Json the way the suites build and read it: objects and arrays from braces, parsing that reports what went
// wrong, the member names, and the elements by value (a range-for over a temporary's array() would dangle).

namespace updraft::test
{

class JsonOps
{
public:
    using Json = base::Json;

    static Json object() { return Json(Json::Object{}); }

    static Json object(std::initializer_list<std::pair<std::string, Json>> members)
    {
        Json json = object();

        for (const auto& [k, v] : members)
        {
            json.set(k, v);
        }

        return json;
    }

    static Json array() { return Json(Json::Array{}); }

    static Json array(std::initializer_list<Json> items) { return Json(Json::Array(items)); }

    static Json array(const std::vector<std::string>& items)
    {
        Json::Array currentObject;

        for (const std::string& s : items)
        {
            currentObject.emplace_back(s);
        }

        return Json(std::move(currentObject));
    }

    // The document, or null when it does not parse (error says why).
    static Json parse(std::string_view text, JsonParseError* error = nullptr)
    {
        std::string why;
        auto parsed = Json::parse(text, &why);

        if (error)
        {
            error->error = parsed ? JsonParseError::NoError : JsonParseError::IllegalValue;
            error->message = why;
        }

        return parsed ? std::move(*parsed) : Json();
    }

    static Json::Array items(const Json& j) { return j.array(); }

    // a[i] = v on an array (QJsonArray::operator[]): nothing when i is past the end.
    static void setAt(Json& a, std::size_t i, Json v)
    {
        Json::Array arr = a.array();

        if (i >= arr.size())
        {
            return;
        }

        arr[i] = std::move(v);
        a = Json(std::move(arr));
    }

    static std::vector<std::string> keys(const Json& j)
    {
        std::vector<std::string> out;

        for (const auto& [k, v] : j.object())
        {
            out.push_back(k);
        }

        return out;
    }

    static std::vector<std::string> strings(const Json& j)
    {
        std::vector<std::string> out;

        for (const Json& v : j.array())
        {
            out.push_back(v.asString());
        }

        return out;
    }
};

} // namespace updraft::test

namespace updraft::base
{

// Range-for over a JSON array, as over a QJsonArray (found by argument-dependent lookup: Json has no begin()).
inline Json::Array::const_iterator begin(const Json& j)
{
    return j.array().begin();
}

inline Json::Array::const_iterator end(const Json& j)
{
    return j.array().end();
}

} // namespace updraft::base
