#include "updraft/base/Json.h"

#include "Parser.h"
#include "Writer.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace updraft::base
{

namespace
{

const Json kNull;
const std::string kEmptyString;
const Json::Array kEmptyArray;
const Json::Object kEmptyObject;

}

const Json* Json::Object::find(std::string_view key) const
{
    const auto isBefore = [](const Entry& e, std::string_view k)
    {
        return e.first < k;
    };

    const auto it = std::lower_bound(m_entries.begin(), m_entries.end(), key, isBefore);

    return it != m_entries.end() && it->first == key ? &it->second : nullptr;
}

std::vector<Json::Object::Entry>::iterator Json::Object::lower(std::string_view key)
{
    const auto isBefore = [](const Entry& e, std::string_view k)
    {
        return e.first < k;
    };

    return std::lower_bound(m_entries.begin(), m_entries.end(), key, isBefore);
}

Json& Json::Object::operator[](std::string_view key)
{
    auto it = lower(key);

    if (it == m_entries.end() || it->first != key)
    {
        it = m_entries.insert(it, Entry(std::string(key), Json()));
    }

    return it->second;
}

bool Json::Object::erase(std::string_view key)
{
    const auto it = lower(key);

    if (it == m_entries.end() || it->first != key)
    {
        return false;
    }

    m_entries.erase(it);
    return true;
}

std::optional<Json> Json::parse(std::string_view text, std::string* err, const ParseOptions& opt)
{
    return Parser(text, opt).run(err);
}

std::string Json::dump(int indent) const
{
    std::string out;

    Writer(out, indent).write(*this, 0);
    return out;
}

std::string Json::dumpPretty() const
{
    std::string out;

    Writer(out, 4, true).write(*this, 0);
    return out + '\n';
}

std::int64_t Json::asInt(std::int64_t def) const
{
    if (!isNumber())
    {
        return def;
    }

    const double number = std::get<double>(m_v);

    return std::fabs(number) < 9.2e18 ? static_cast<std::int64_t>(number) : def;
}

std::optional<std::int64_t> Json::integer() const
{
    if (!isNumber())
    {
        return std::nullopt;
    }

    const double number = std::get<double>(m_v);

    if (number != std::floor(number) || std::fabs(number) >= 9.2e18)
    {
        return std::nullopt;
    }

    return static_cast<std::int64_t>(number);
}

const std::string& Json::asString() const&
{
    return isString() ? std::get<std::string>(m_v) : kEmptyString;
}

const Json::Array& Json::array() const&
{
    return isArray() ? std::get<Array>(m_v) : kEmptyArray;
}

const Json::Object& Json::object() const&
{
    return isObject() ? std::get<Object>(m_v) : kEmptyObject;
}

std::string Json::asString() &&
{
    return isString() ? std::move(std::get<std::string>(m_v)) : std::string();
}

Json::Array Json::array() &&
{
    return isArray() ? std::move(std::get<Array>(m_v)) : Array();
}

Json::Object Json::object() &&
{
    return isObject() ? std::move(std::get<Object>(m_v)) : Object();
}

const Json& Json::operator[](std::string_view key) const&
{
    const Json* found = isObject() ? object().find(key) : nullptr;

    return found ? *found : kNull;
}

Json Json::operator[](std::string_view key) &&
{
    return std::as_const(*this)[key];
}

Json Json::operator[](std::size_t index) &&
{
    return std::as_const(*this)[index];
}

const Json& Json::operator[](std::size_t index) const&
{
    return isArray() && index < array().size() ? array()[index] : kNull;
}

std::size_t Json::size() const
{
    return isArray() ? array().size() : (isObject() ? object().size() : 0);
}

Json& Json::set(std::string_view key, Json v)
{
    if (isNull())
    {
        m_v = Object();
    }

    if (isObject())
    {
        std::get<Object>(m_v)[key] = std::move(v);
    }

    return *this;
}

bool Json::erase(std::string_view key)
{
    return isObject() && std::get<Object>(m_v).erase(key);
}

Json& Json::push(Json v)
{
    if (isNull())
    {
        m_v = Array();
    }

    if (isArray())
    {
        std::get<Array>(m_v).push_back(std::move(v));
    }

    return *this;
}

} // namespace updraft::base
