#include "updraft/uds/JsonPath.h"

#include "updraft/base/Text.h"

#include <charconv>
#include <cstdio>

namespace updraft::uds
{

using base::Json;
using base::Text;

// One dotted part: a key (anything but brackets) followed by any number of [digits]. The shape is checked
// before the numbers, so a malformed part is "invalid" whatever its indexes.
bool JsonPath::parsePart(const std::string& p, std::vector<JsonPath::Segment>* out, bool* range)
{
    const std::size_t open = p.find('[');
    const std::string key = p.substr(0, open);

    if (key.find(']') != std::string::npos)
    {
        return false;
    }

    std::vector<std::string> digits;

    for (std::size_t i = open; i != std::string::npos && i < p.size();)
    {
        if (p[i] != '[')
        {
            return false;
        }

        const std::size_t close = p.find(']', i);

        if (close == std::string::npos || close == i + 1)
        {
            return false;
        }

        digits.push_back(p.substr(i + 1, close - i - 1));

        if (digits.back().find_first_not_of("0123456789") != std::string::npos)
        {
            return false;
        }

        i = close + 1;
    }

    if (key.empty() && digits.empty())
    {
        return false;
    }

    std::vector<JsonPath::Segment> segs;

    if (!key.empty())
    {
        segs.push_back({ key, -1 });
    }

    for (const std::string& d : digits)
    {
        int n = 0;

        const auto [ptr, ec] = std::from_chars(d.data(), d.data() + d.size(), n);
        if (ec != std::errc() || n > 100000)
        {
            *range = true;

            return false;
        }

        segs.push_back({ {}, n });
    }

    out->insert(out->end(), segs.begin(), segs.end());
    return true;
}

std::optional<JsonPath> JsonPath::parse(const std::string& path, std::string* err)
{
    if (path.empty())
    {
        *err = "empty JSON path";

        return std::nullopt;
    }

    JsonPath jp;

    for (const std::string& p : Text::split(path, '.'))
    {
        bool range = false;

        if (parsePart(p, &jp.m_segs, &range))
        {
            continue;
        }

        *err = range ? "array index out of range in '" + path + "'" : "invalid JSON path '" + path + "'";

        return std::nullopt;
    }

    return jp;
}

bool JsonPath::setAt(Json& cur, const std::vector<Segment>& segs, std::size_t i, Json& value, std::string* err)
{
    if (i == segs.size())
    {
        cur = std::move(value);
        return true;
    }

    const Segment& segment = segs[i];

    if (segment.isIndex())
    {
        if (!cur.isArray() && !cur.isNull())
        {
            *err = "value is not an array at [" + std::to_string(segment.index) + "]";

            return false;
        }

        Json::Array arr = cur.array();

        if (std::size_t(segment.index) > arr.size())
        {
            *err = "array index " + std::to_string(segment.index) + " is past the end";

            return false;
        }

        if (std::size_t(segment.index) == arr.size())
        {
            arr.emplace_back();
        }

        if (!setAt(arr[std::size_t(segment.index)], segs, i + 1, value, err))
        {
            return false;
        }

        cur = Json(std::move(arr));
        return true;
    }

    if (!cur.isObject() && !cur.isNull())
    {
        *err = "value is not an object at '" + segment.key + "'";

        return false;
    }

    Json::Object obj = cur.object();

    if (!setAt(obj[segment.key], segs, i + 1, value, err))
    {
        return false;
    }

    cur = Json(std::move(obj));
    return true;
}

bool JsonPath::set(Json& root, Json value, std::string* err) const
{
    return setAt(root, m_segs, 0, value, err);
}

const Json* JsonPath::follow(const Json& from, const Segment& segment)
{
    if (!segment.isIndex())
    {
        return from.isObject() ? from.object().find(segment.key) : nullptr;
    }

    if (!from.isArray() || std::size_t(segment.index) >= from.array().size())
    {
        return nullptr;
    }

    return &from.array()[std::size_t(segment.index)];
}

const Json* JsonPath::get(const Json& root) const
{
    const Json* found = &root;

    for (const Segment& segment : m_segs)
    {
        found = follow(*found, segment);

        if (!found)
        {
            return nullptr;
        }
    }

    return found;
}

std::optional<Json> JsonPath::value(const std::string& arg, std::string* err)
{
    if (arg.rfind("json:", 0) != 0)
    {
        return Json(arg);
    }

    Json::ParseOptions options;
    options.refuseDuplicateKeys = false;
    const auto parsed = Json::parse("[" + arg.substr(5) + "]", nullptr, options);

    if (!parsed || parsed->array().size() != 1)
    {
        *err = "invalid JSON value after 'json:'";

        return std::nullopt;
    }

    return parsed->array()[0];
}

std::string JsonPath::text(const Json& v)
{
    if (v.isString())
    {
        return v.asString();
    }

    if (v.isBool())
    {
        return v.asBool() ? "true" : "false";
    }

    if (v.isNull())
    {
        return {};
    }

    if (v.isNumber())
    {
        char buf[40];

        std::snprintf(buf, sizeof buf, "%.17g", v.asNumber());
        return buf;
    }

    return v.dump();
}

std::optional<Json> JsonPath::document(std::string_view text, std::string* err)
{
    Json::ParseOptions options;
    options.refuseDuplicateKeys = false;
    auto doc = Json::parse(text, err, options);

    if (doc && !doc->isObject() && !doc->isArray())
    {
        if (err)
        {
            *err = "the document is neither an object nor an array";
        }

        return std::nullopt;
    }

    return doc;
}

// Qt's indented layout, so files written before keep their bytes: four spaces per level, and an empty object or
// array still opens and closes on two lines.
void JsonPath::writeIndented(const Json& v, int level, std::string* out)
{
    if (!v.isObject() && !v.isArray())
    {
        *out += v.dump();
        return;
    }

    const std::string inner((std::size_t(level) + 1) * 4, ' ');

    *out += v.isObject() ? "{\n" : "[\n";

    std::size_t left = v.size();

    const auto item = [&](const Json& x)
    {
        writeIndented(x, level + 1, out);
        *out += --left ? ",\n" : "\n";
    };

    if (v.isObject())
    {
        for (const auto& [k, x] : v.object())
        {
            *out += inner + Json(k).dump() + ": ";
            item(x);
        }
    }
    else
    {
        for (const Json& x : v.array())
        {
            *out += inner;
            item(x);
        }
    }

    *out += std::string(std::size_t(level) * 4, ' ') + (v.isObject() ? "}" : "]");
}

std::string JsonPath::write(const Json& doc)
{
    std::string out;

    writeIndented(doc, 0, &out);
    return out + "\n";
}

} // namespace updraft::uds
