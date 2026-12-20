#pragma once
// base::Json the way the suites build and read it: objects and arrays from braces, parsing that reports what went
// wrong, the member names, and the elements by value (a range-for over a temporary's array() would dangle).
#include "updraft/base/Json.h"

#include <initializer_list>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace updraft::test {

class JsonParseError {
public:
    enum ParseError { NoError = 0, UnterminatedObject, MissingNameSeparator, UnterminatedArray, IllegalValue, GarbageAtEnd };
    ParseError error = NoError;
    int offset = 0;
    std::string message;
    std::string errorString() const { return error == NoError ? "no error occurred" : message; }
};

class JsonOps {
public:
    using Json = base::Json;

    static Json object() { return Json(Json::Object{}); }
    static Json object(std::initializer_list<std::pair<std::string, Json>> members)
    {
        Json o = object();
        for (const auto &[k, v] : members) o.set(k, v);
        return o;
    }
    static Json array() { return Json(Json::Array{}); }
    static Json array(std::initializer_list<Json> items) { return Json(Json::Array(items)); }
    static Json array(const std::vector<std::string> &items)
    {
        Json::Array a;
        for (const std::string &s : items) a.emplace_back(s);
        return Json(std::move(a));
    }

    // The document, or null when it does not parse (error says why).
    static Json parse(std::string_view text, JsonParseError *error = nullptr)
    {
        std::string why;
        auto j = Json::parse(text, &why);
        if (error) {
            error->error = j ? JsonParseError::NoError : JsonParseError::IllegalValue;
            error->message = why;
        }
        return j ? std::move(*j) : Json();
    }
    static Json::Array items(const Json &j) { return j.array(); }
    static std::vector<std::string> keys(const Json &j)
    {
        std::vector<std::string> out;
        for (const auto &[k, v] : j.object()) out.push_back(k);
        return out;
    }
    static std::vector<std::string> strings(const Json &j)
    {
        std::vector<std::string> out;
        for (const Json &v : j.array()) out.push_back(v.asString());
        return out;
    }
};

} // namespace updraft::test
