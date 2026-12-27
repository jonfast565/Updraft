// +--------------------------------------------------------------------------------------------------+
// | File:        Json.h                                                                              |
// | Description: A JSON value (RFC 8259).                                                            |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Export.h"
#include "updraft/base/JsonParseOptions.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace updraft::base
{

// A JSON value (RFC 8259). Numbers are doubles; objects keep their keys sorted, so dump() is deterministic.
// Reading an absent key or a value of the wrong type yields a null/empty value or the caller's default, never throws.
class UPDRAFT_BASE_EXPORT Json
{
public:
    enum class Type
    {
        Null,
        Bool,
        Number,
        String,
        Array,
        Object
    };
    using Array = std::vector<Json>;

    // Sorted key/value pairs.
    class UPDRAFT_BASE_EXPORT Object
    {
    public:
        using Entry = std::pair<std::string, Json>;

        bool contains(std::string_view key) const { return find(key) != nullptr; }

        const Json* find(std::string_view key) const;
        Json& operator[](std::string_view key); // inserts null when absent
        bool erase(std::string_view key);

        std::size_t size() const { return m_entries.size(); }

        bool empty() const { return m_entries.empty(); }

        std::vector<Entry>::const_iterator begin() const { return m_entries.begin(); }

        std::vector<Entry>::const_iterator end() const { return m_entries.end(); }

        friend bool operator==(const Object& a, const Object& b) { return a.m_entries == b.m_entries; }

    private:
        std::vector<Entry>::iterator lower(std::string_view key);
        std::vector<Entry> m_entries;
    };

    using ParseOptions = JsonParseOptions;

    Json() = default;

    Json(std::nullptr_t) {}

    Json(bool b)
        : m_v(b)
    {}

    Json(int n)
        : m_v(static_cast<double>(n))
    {}

    Json(std::int64_t n)
        : m_v(static_cast<double>(n))
    {}

    Json(double n)
        : m_v(n)
    {}

    Json(const char* s)
        : m_v(std::string(s))
    {}

    Json(std::string s)
        : m_v(std::move(s))
    {}

    Json(std::string_view s)
        : m_v(std::string(s))
    {}

    Json(Array a)
        : m_v(std::move(a))
    {}

    Json(Object o)
        : m_v(std::move(o))
    {}

    // Strict parse of the whole text: nullopt (with `*err` set to a reason and byte offset) on any deviation, including
    // invalid UTF-8, lone surrogates, control characters in strings, leading zeros and trailing content.
    static std::optional<Json> parse(std::string_view text, std::string* err = nullptr, const ParseOptions& opt = {});

    // indent < 0: compact; otherwise that many spaces per level. NaN and infinity become null.
    std::string dump(int indent = -1) const;
    // Four spaces per level, an empty array or object opened and closed on two lines, and a final newline: the layout
    // of Qt's indented documents, byte for byte, for files that are compared or diffed.
    std::string dumpPretty() const;

    Type type() const { return static_cast<Type>(m_v.index()); }

    bool isNull() const { return type() == Type::Null; }

    bool isBool() const { return type() == Type::Bool; }

    bool isNumber() const { return type() == Type::Number; }

    bool isString() const { return type() == Type::String; }

    bool isArray() const { return type() == Type::Array; }

    bool isObject() const { return type() == Type::Object; }

    bool asBool(bool def = false) const { return isBool() ? std::get<bool>(m_v) : def; }

    double asNumber(double def = 0) const { return isNumber() ? std::get<double>(m_v) : def; }

    std::int64_t asInt(std::int64_t def = 0) const; // the number truncated; def when not a number or out of range
    std::optional<std::int64_t> integer() const;    // a number with an integral value in range, else nullopt
    const std::string& asString() const&;           // empty when not a string
    const Array& array() const&;                    // empty when not an array
    const Object& object() const&;                  // empty when not an object
    // Of a value that is gone after the statement: its own copy, so that `for (... : make().array())` is right too.
    std::string asString() &&;
    Array array() &&;
    Object object() &&;

    // Object member (null when absent or not an object) and array element (null when out of range).
    const Json& operator[](std::string_view key) const&;
    const Json& operator[](std::size_t index) const&;
    Json operator[](std::string_view key) &&;
    Json operator[](std::size_t index) &&;

    bool contains(std::string_view key) const { return isObject() && object().contains(key); }

    std::size_t size() const; // elements of an array, members of an object, else 0

    // Mutation: set() turns a null into an object, push() a null into an array; on any other type they do nothing.
    Json& set(std::string_view key, Json v);
    Json& push(Json v);
    bool erase(std::string_view key); // an object member; false when absent or not an object

    friend bool operator==(const Json& a, const Json& b) { return a.m_v == b.m_v; }

    friend bool operator!=(const Json& a, const Json& b) { return !(a == b); }

private:
    std::variant<std::monostate, bool, double, std::string, Array, Object> m_v;
};

} // namespace updraft::base
