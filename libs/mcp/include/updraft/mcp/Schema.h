// +--------------------------------------------------------------------------------------------------+
// | File:        Schema.h                                                                            |
// | Description: What a value has to look like: told to clients as JSON Schema, and checked here by  |
// |              the same description.                                                               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"
#include "updraft/mcp/Export.h"

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace updraft::mcp
{

// What a value has to look like: told to clients as JSON Schema, and checked here by the same description. Only the few
// kinds that tools need.
class UPDRAFT_MCP_EXPORT Schema
{
public:
    using Field = std::pair<std::string, Schema>;
    static constexpr std::size_t kMaxText = 4096;
    static constexpr std::size_t kMaxItems = 1000;

    static Schema text(std::string about, std::size_t most = kMaxText);
    static Schema choice(std::string about, std::vector<std::string> values);
    static Schema whole(std::string about, std::int64_t least, std::int64_t most);
    static Schema flag(std::string about);
    static Schema list(std::string about, Schema of, std::size_t most = kMaxItems);
    static Schema object(std::string about, std::vector<Field> fields); // and nothing else in it
    static Schema open(std::string about);                              // any object: whoever takes it checks it
    static Schema any(std::string about);                               // any value

    Schema needed() const
    {
        Schema schema = *this;
        schema.m_needed = true;

        return schema;
    }

    Schema orNull() const
    {
        Schema schema = *this;
        schema.m_null = true;

        return schema;
    }

    bool isNeeded() const { return m_needed; }

    Schema& add(std::string name, Schema s)
    {
        m_fields.emplace_back(std::move(name), std::move(s));
        return *this;
    } // of an object

    const std::vector<Field>& fields() const { return m_fields; }

    base::Json toJson() const;
    // "" or the first thing that is wrong, with its place: "changes[2].rollout must be 0 to 100".
    std::string problem(const base::Json& value, const std::string& place = {}) const;

private:
    enum class Kind
    {
        Text,
        Choice,
        Whole,
        Flag,
        List,
        Object,
        Open,
        Any
    };

    Schema(Kind k, std::string about)
        : m_kind(k),
          m_about(std::move(about))
    {}

    std::string objectProblem(const base::Json& value, const std::string& place) const;
    std::string listProblem(const base::Json& value, const std::string& place) const;

    Kind m_kind;
    std::string m_about;
    bool m_needed = false;
    bool m_null = false;
    std::int64_t m_least = 0;
    std::int64_t m_most = 0;
    std::vector<std::string> m_values;
    std::vector<Schema> m_of; // of a list: one
    std::vector<Field> m_fields;
};

} // namespace updraft::mcp
