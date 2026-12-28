// IniText, JsonPath and EnvSnippet against the Qt code they replace (kept below in `reference`, as it was in
// OpsText.cpp and OpsEnvVars.cpp).
#include "Ini.h"

#include "Seg.h"
#include "support/JsonOps.h"
#include "support/ListOps.h"
#include "support/TextOps.h"
#include "updraft/base/Text.h"
#include "updraft/uds/EnvSnippet.h"

#include <array>
#include <cstdint>
#include <cstring>
#include <iterator>
#include <regex>
#include <string>
#include <utility>
#include <vector>

namespace reference
{

Ini Ini::parse(const std::string& raw)
{
    Ini ini;
    std::string text = std::string(raw);

    if (::updraft::base::Text::contains(text, std::string("\r\n")))
    {
        ini.eol = std::string("\r\n");
    }

    text = ::updraft::base::Text::replaceAll(text, std::string(1, '\r'), "");
    ini.lines = ::updraft::base::Text::split(text, '\n');

    if (!ini.lines.empty() && ini.lines.back().empty())
    {
        ini.lines.pop_back();
    }

    return ini;
}

bool Ini::header(const std::string& line, std::string* name)
{
    const std::string trimmed = ::updraft::base::Text::trimmed(line);

    if (trimmed.size() < 2 || trimmed.front() != '[' || trimmed.back() != ']')
    {
        return false;
    }

    *name = ::updraft::base::Text::trimmed(::updraft::test::TextOps::mid(trimmed, 1, std::ssize(trimmed) - 2));

    return true;
}

std::pair<int, int> Ini::section(const std::string& sec) const
{
    for (int i = 0; i < std::ssize(lines); ++i)
    {
        std::string text;

        if (!header(lines[i], &text) || ::updraft::test::TextOps::compareCi(text, sec) != 0)
        {
            continue;
        }

        int j = i + 1;

        while (j < std::ssize(lines) && !header(lines[j], &text))
        {
            ++j;
        }

        return { i + 1, j };
    }

    return { -1, -1 };
}

int Ini::findKey(int b, int e, const std::string& key) const
{
    for (int i = b; i < e; ++i)
    {
        const std::string trimmed = ::updraft::base::Text::trimmed(lines[i]);

        if (trimmed.empty() || trimmed.starts_with(';') || trimmed.starts_with('#'))
        {
            continue;
        }

        const int eq = static_cast<std::int64_t>(trimmed.find('='));
        if (eq > 0 &&
            ::updraft::test::TextOps::compareCi(::updraft::base::Text::trimmed(trimmed.substr(0, eq)), key) == 0)
        {
            return i;
        }
    }

    return -1;
}

void Ini::set(const std::string& sec, const std::string& key, const std::string& val)
{
    const auto [b, e] = section(sec);
    const std::string line = key + '=' + val;

    if (b < 0)
    {
        if (!lines.empty() && !::updraft::base::Text::trimmed(lines.back()).empty())
        {
            ::updraft::test::ListOps::append(lines, { std::string() });
        }

        ::updraft::test::ListOps::append(lines, { '[' + sec + ']', line });
        return;
    }

    const int k = findKey(b, e, key);
    if (k >= 0)
    {
        lines[k] = line;
        return;
    }

    int at = e;

    while (at > b && ::updraft::base::Text::trimmed(lines[at - 1]).empty())
    {
        --at;
    }

    lines.insert(lines.begin() + at, line);
}

bool Ini::remove(const std::string& sec, const std::string& key)
{
    const auto [b, e] = section(sec);

    if (b < 0)
    {
        return false;
    }

    const int k = findKey(b, e, key);

    if (k < 0)
    {
        return false;
    }

    lines.erase(lines.begin() + k);
    return true;
}

std::optional<std::string> Ini::get(const std::string& sec, const std::string& key) const
{
    const auto [b, e] = section(sec);

    if (b < 0)
    {
        return std::nullopt;
    }

    const int k = findKey(b, e, key);

    if (k < 0)
    {
        return std::nullopt;
    }

    const std::string trimmed = ::updraft::base::Text::trimmed(lines[k]);

    return ::updraft::base::Text::trimmed(
        ::updraft::test::TextOps::mid(trimmed, static_cast<std::int64_t>(trimmed.find('=')) + 1));
}

::updraft::base::Json setPath(const ::updraft::base::Json& cur, const std::vector<Seg>& segs, int i,
                              const ::updraft::base::Json& val, std::string* err)
{
    if (i == std::ssize(segs))
    {
        return val;
    }

    const Seg& seg = segs[i];

    if (seg.isIndex())
    {
        if (!cur.isArray() && !cur.isNull() && !cur.isNull())
        {
            *err =
                ::updraft::base::Text::qtArg(std::string("value is not an array at [%1]"), std::to_string(seg.index));

            return ::updraft::base::Json();
        }

        ::updraft::base::Json arr = cur;

        if (seg.index > std::ssize(arr))
        {
            *err =
                ::updraft::base::Text::qtArg(std::string("array index %1 is past the end"), std::to_string(seg.index));

            return ::updraft::base::Json();
        }

        const ::updraft::base::Json child = setPath(
            seg.index < std::ssize(arr) ? arr[seg.index] : ::updraft::base::Json(nullptr), segs, i + 1, val, err);

        if (!err->empty())
        {
            return ::updraft::base::Json();
        }

        if (seg.index == std::ssize(arr))
        {
            arr.push(child);
        }
        else
        {
            ::updraft::test::JsonOps::setAt(arr, seg.index, child);
        }

        return arr;
    }

    if (!cur.isObject() && !cur.isNull() && !cur.isNull())
    {
        *err = ::updraft::base::Text::qtArg(std::string("value is not an object at '%1'"), seg.key);

        return ::updraft::base::Json();
    }

    ::updraft::base::Json obj = cur;
    const ::updraft::base::Json child = setPath(obj[seg.key], segs, i + 1, val, err);

    if (!err->empty())
    {
        return ::updraft::base::Json();
    }

    obj.set(seg.key, child);
    return obj;
}

} // namespace reference
