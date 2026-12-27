#include "updraft/uds/TextEdit.h"
#include "updraft/base/Text.h"

#include <charconv>
#include <cstdio>

namespace updraft::uds
{

using base::Json;
using base::Text;

// ---------- IniText ----------
IniText IniText::parse(std::string_view text)
{
    IniText ini;

    if (text.find("\r\n") != std::string_view::npos)
    {
        ini.m_eol = "\r\n";
    }

    std::string t;

    for (const char c : text)
    {
        if (c != '\r')
        {
            t += c;
        }
    }

    ini.m_lines = Text::split(t, '\n');

    if (!ini.m_lines.empty() && ini.m_lines.back().empty())
    {
        ini.m_lines.pop_back();
    }

    return ini;
}

std::string IniText::serialize() const
{
    return m_lines.empty() ? std::string() : Text::join(m_lines, m_eol) + m_eol;
}

bool IniText::sameName(const std::string& a, const std::string& b)
{
    return a == b || Text::lowerUnicode(a) == Text::lowerUnicode(b);
}

bool IniText::header(const std::string& line, std::string* name)
{
    const std::string t = Text::trimmedUnicode(line);

    if (t.size() < 2 || t.front() != '[' || t.back() != ']')
    {
        return false;
    }

    *name = Text::trimmedUnicode(std::string_view(t).substr(1, t.size() - 2));
    return true;
}

std::pair<int, int> IniText::section(const std::string& sec) const
{
    const int n = int(m_lines.size());
    for (int i = 0; i < n; ++i)
    {
        std::string name;

        if (!header(m_lines[std::size_t(i)], &name) || !sameName(name, sec))
        {
            continue;
        }

        int j = i + 1;

        while (j < n && !header(m_lines[std::size_t(j)], &name))
        {
            ++j;
        }

        return { i + 1, j };
    }

    return { -1, -1 };
}

int IniText::findKey(int b, int e, const std::string& key) const
{
    for (int i = b; i < e; ++i)
    {
        const std::string t = Text::trimmedUnicode(m_lines[std::size_t(i)]);

        if (t.empty() || t[0] == ';' || t[0] == '#')
        {
            continue;
        }

        const std::size_t eq = t.find('=');
        if (eq != std::string::npos && eq > 0 && sameName(Text::trimmedUnicode(std::string_view(t).substr(0, eq)), key))
        {
            return i;
        }
    }

    return -1;
}

void IniText::set(const std::string& sec, const std::string& key, const std::string& val)
{
    const auto [b, e] = section(sec);
    const std::string line = key + "=" + val;

    if (b < 0)
    {
        if (!m_lines.empty() && !Text::trimmedUnicode(m_lines.back()).empty())
        {
            m_lines.emplace_back();
        }

        m_lines.push_back("[" + sec + "]");
        m_lines.push_back(line);
        return;
    }

    const int k = findKey(b, e, key);
    if (k >= 0)
    {
        m_lines[std::size_t(k)] = line;
        return;
    }

    int at = e;

    while (at > b && Text::trimmedUnicode(m_lines[std::size_t(at - 1)]).empty())
    {
        --at;
    }

    m_lines.insert(m_lines.begin() + at, line);
}

bool IniText::remove(const std::string& sec, const std::string& key)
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

    m_lines.erase(m_lines.begin() + k);
    return true;
}

std::optional<std::string> IniText::get(const std::string& sec, const std::string& key) const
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

    const std::string t = Text::trimmedUnicode(m_lines[std::size_t(k)]);
    return Text::trimmedUnicode(std::string_view(t).substr(t.find('=') + 1));
}

// ---------- JsonPath ----------
namespace
{

// One dotted part: a key (anything but brackets) followed by any number of [digits]. The shape is checked
// before the numbers, so a malformed part is "invalid" whatever its indexes.
bool parsePart(const std::string& p, std::vector<JsonPath::Segment>* out, bool* range)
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

} // namespace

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

    const Segment& s = segs[i];

    if (s.isIndex())
    {
        if (!cur.isArray() && !cur.isNull())
        {
            *err = "value is not an array at [" + std::to_string(s.index) + "]";
            return false;
        }

        Json::Array arr = cur.array();

        if (std::size_t(s.index) > arr.size())
        {
            *err = "array index " + std::to_string(s.index) + " is past the end";
            return false;
        }

        if (std::size_t(s.index) == arr.size())
        {
            arr.emplace_back();
        }

        if (!setAt(arr[std::size_t(s.index)], segs, i + 1, value, err))
        {
            return false;
        }

        cur = Json(std::move(arr));
        return true;
    }

    if (!cur.isObject() && !cur.isNull())
    {
        *err = "value is not an object at '" + s.key + "'";
        return false;
    }

    Json::Object obj = cur.object();

    if (!setAt(obj[s.key], segs, i + 1, value, err))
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

const Json* JsonPath::get(const Json& root) const
{
    const Json* cur = &root;

    for (const Segment& s : m_segs)
    {
        if (s.isIndex())
        {
            if (!cur->isArray() || std::size_t(s.index) >= cur->array().size())
            {
                return nullptr;
            }

            cur = &cur->array()[std::size_t(s.index)];
        }
        else
        {
            cur = cur->isObject() ? cur->object().find(s.key) : nullptr;

            if (!cur)
            {
                return nullptr;
            }
        }
    }

    return cur;
}

std::optional<Json> JsonPath::value(const std::string& arg, std::string* err)
{
    if (arg.rfind("json:", 0) != 0)
    {
        return Json(arg);
    }

    Json::ParseOptions o;
    o.refuseDuplicateKeys = false;
    const auto v = Json::parse("[" + arg.substr(5) + "]", nullptr, o);

    if (!v || v->array().size() != 1)
    {
        *err = "invalid JSON value after 'json:'";
        return std::nullopt;
    }

    return v->array()[0];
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
    Json::ParseOptions o;
    o.refuseDuplicateKeys = false;
    auto doc = Json::parse(text, err, o);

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
