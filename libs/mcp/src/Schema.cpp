#include "updraft/mcp/Schema.h"

#include <algorithm>

namespace updraft::mcp
{

using base::Json;

Schema Schema::text(std::string about, std::size_t most)
{
    Schema schema(Kind::Text, std::move(about));
    schema.m_most = std::int64_t(most);

    return schema;
}

Schema Schema::choice(std::string about, std::vector<std::string> values)
{
    Schema schema(Kind::Choice, std::move(about));
    schema.m_values = std::move(values);

    return schema;
}

Schema Schema::whole(std::string about, std::int64_t least, std::int64_t most)
{
    Schema schema(Kind::Whole, std::move(about));
    schema.m_least = least;
    schema.m_most = most;

    return schema;
}

Schema Schema::flag(std::string about)
{
    return Schema(Kind::Flag, std::move(about));
}

Schema Schema::open(std::string about)
{
    return Schema(Kind::Open, std::move(about));
}

Schema Schema::any(std::string about)
{
    return Schema(Kind::Any, std::move(about));
}

Schema Schema::list(std::string about, Schema of, std::size_t most)
{
    Schema schema(Kind::List, std::move(about));

    schema.m_of.push_back(std::move(of));
    schema.m_most = std::int64_t(most);
    return schema;
}

Schema Schema::object(std::string about, std::vector<Field> fields)
{
    Schema schema(Kind::Object, std::move(about));
    schema.m_fields = std::move(fields);

    return schema;
}

Json Schema::toJson() const
{
    static const char* const kNames[] = { "string", "string", "integer", "boolean", "array", "object", "object", "" };
    const std::string name = kNames[int(m_kind)];
    Json object = Json::Object{};

    if (!name.empty())
    {
        object.set("type", m_null ? Json(Json::Array{ Json(name), Json("null") }) : Json(name));
    }

    if (!m_about.empty())
    {
        object.set("description", m_about);
    }

    if (m_kind == Kind::Text)
    {
        object.set("maxLength", m_most);
    }

    if (m_kind == Kind::Whole)
    {
        object.set("minimum", m_least).set("maximum", m_most);
    }

    if (m_kind == Kind::List)
    {
        object.set("items", m_of.front().toJson()).set("maxItems", m_most);
    }

    if (m_kind == Kind::Choice)
    {
        Json values = Json::Array{};

        for (const std::string& v : m_values)
        {
            values.push(v);
        }

        if (m_null)
        {
            values.push(Json());
        }

        object.set("enum", std::move(values));
    }

    if (m_kind != Kind::Object)
    {
        return object;
    }

    Json properties = Json::Object{};
    Json needed = Json::Array{};

    for (const auto& [field, schema] : m_fields)
    {
        properties.set(field, schema.toJson());

        if (schema.isNeeded())
        {
            needed.push(field);
        }
    }

    object.set("properties", std::move(properties)).set("additionalProperties", false);

    if (needed.size() > 0)
    {
        object.set("required", std::move(needed));
    }

    return object;
}

std::string Schema::problem(const Json& v, const std::string& place) const
{
    const std::string what = place.empty() ? "the value" : place;

    if (v.isNull() && m_null)
    {
        return {};
    }

    switch (m_kind)
    {
    case Kind::Text:
        if (!v.isString())
        {
            return what + " must be text";
        }

        return v.asString().size() > std::size_t(m_most)
                   ? what + " is too long: at most " + std::to_string(m_most) + " bytes"
                   : std::string();
    case Kind::Choice:
    {
        if (v.isString() && std::ranges::find(m_values, v.asString()) != m_values.end())
        {
            return {};
        }

        std::string all;

        for (const std::string& one : m_values)
        {
            all += (all.empty() ? "" : ", ") + one;
        }

        return what + " must be one of: " + all;
    }
    case Kind::Whole:
    {
        const auto number = v.integer();

        return number && *number >= m_least && *number <= m_most
                   ? std::string()
                   : what + " must be a whole number from " + std::to_string(m_least) + " to " + std::to_string(m_most);
    }
    case Kind::Flag:
        return v.isBool() ? std::string() : what + " must be true or false";
    case Kind::List:
        return listProblem(v, what);
    case Kind::Object:
        return objectProblem(v, place);
    case Kind::Open:
        return v.isObject() ? std::string() : what + " must be an object";
    case Kind::Any:
        return {};
    }

    return {};
}

std::string Schema::listProblem(const Json& v, const std::string& place) const
{
    if (!v.isArray())
    {
        return place + " must be a list";
    }

    if (v.size() > std::size_t(m_most))
    {
        return place + " has too many entries: at most " + std::to_string(m_most);
    }

    for (std::size_t i = 0; i < v.size(); ++i)
    {
        if (const std::string why = m_of.front().problem(v[i], place + "[" + std::to_string(i) + "]"); !why.empty())
        {
            return why;
        }
    }

    return {};
}

std::string Schema::objectProblem(const Json& v, const std::string& place) const
{
    if (!v.isObject())
    {
        return (place.empty() ? "the arguments" : place) + " must be an object";
    }

    const std::string before = place.empty() ? "" : place + ".";

    for (const auto& [name, value] : v.object())
    {
        auto matches = [&n = name](const Field& f)
        {
            return f.first == n;
        };

        const auto it = std::ranges::find_if(m_fields, std::move(matches));

        if (it == m_fields.end())
        {
            return "unknown argument '" + before + name.substr(0, 60) + "'";
        }

        if (const std::string why = it->second.problem(value, before + name); !why.empty())
        {
            return why;
        }
    }

    for (const auto& [name, schema] : m_fields)
    {
        if (schema.isNeeded() && !v.contains(name))
        {
            return before + name + " is missing";
        }
    }

    return {};
}

} // namespace updraft::mcp
