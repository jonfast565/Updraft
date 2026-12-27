#include "updraft/base/Json.h"

#include <algorithm>
#include <cctype>
#include <charconv>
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

// Doubles as text. The C++ library of Mac OS X before 13.3 (writing) and 26 (reading) has no such functions: the client for
// old Macs is built with UPDRAFT_OLD_CHARCONV and uses C's, in the "C" locale it never leaves.
class Decimal
{
public:
    static bool read(const char* from, const char* to, double* d)
    {
#ifdef UPDRAFT_OLD_CHARCONV
        *d = std::strtod(std::string(from, to).c_str(), nullptr); // the parser has checked the form
        const bool zero = std::all_of(from,
                                      std::find_if(from, to,
                                                   [](char c)
                                                   {
                                                       return c == 'e' || c == 'E';
                                                   }),
                                      [](char c)
                                      {
                                          return c < '1' || c > '9';
                                      });
        return std::isfinite(*d) && (*d != 0 || zero);
#else
        return std::from_chars(from, to, *d).ec == std::errc() && std::isfinite(*d);
#endif
    }

    // The shortest text that reads back as the same double.
    static char* write(double d, char* from, char* to)
    {
#ifdef UPDRAFT_OLD_CHARCONV
        int n = 0;

        for (int digits = 1; digits <= 17; ++digits)
        {
            n = std::snprintf(from, std::size_t(to - from), "%.*g", digits, d);

            if (std::strtod(from, nullptr) == d)
            {
                break;
            }
        }

        return from + n;
#else
        return std::to_chars(from, to, d).ptr;
#endif
    }
};

// Recursive-descent parser over a string_view; all state is the cursor and the nesting depth.
class Parser
{
public:
    Parser(std::string_view text, const Json::ParseOptions& opt)
        : m_s(text),
          m_opt(opt)
    {}

    std::optional<Json> run(std::string* err)
    {
        skipSpace();
        auto v = value(0);

        if (v)
        {
            skipSpace();

            if (m_i != m_s.size())
            {
                v = fail("unexpected trailing content");
            }
        }

        if (!v && err)
        {
            *err = m_err + " at byte " + std::to_string(m_errAt);
        }

        return v;
    }

private:
    std::nullopt_t fail(const char* why)
    {
        if (m_err.empty())
        {
            m_err = why;
            m_errAt = m_i;
        }

        return std::nullopt;
    }

    void skipSpace()
    {
        while (m_i < m_s.size() && (m_s[m_i] == ' ' || m_s[m_i] == '\t' || m_s[m_i] == '\n' || m_s[m_i] == '\r'))
        {
            ++m_i;
        }
    }

    bool eat(char c)
    {
        if (m_i < m_s.size() && m_s[m_i] == c)
        {
            ++m_i;
            return true;
        }

        return false;
    }

    bool literal(std::string_view word)
    {
        if (m_s.substr(m_i, word.size()) != word)
        {
            return false;
        }

        m_i += word.size();
        return true;
    }

    std::optional<Json> value(int depth)
    {
        if (m_i >= m_s.size())
        {
            return fail("unexpected end of input");
        }

        switch (m_s[m_i])
        {
        case '{':
            return object(depth);
        case '[':
            return array(depth);
        case '"':
        {
            auto s = string();

            if (!s)
            {
                return std::nullopt;
            }

            return Json(std::move(*s));
        }
        case 't':
            return literal("true") ? std::optional<Json>(Json(true)) : fail("invalid literal");
        case 'f':
            return literal("false") ? std::optional<Json>(Json(false)) : fail("invalid literal");
        case 'n':
            return literal("null") ? std::optional<Json>(Json()) : fail("invalid literal");
        default:
            return number();
        }
    }

    std::optional<Json> number()
    {
        const std::size_t start = m_i;
        eat('-');

        if (eat('0'))
        {
            if (m_i < m_s.size() && std::isdigit(static_cast<unsigned char>(m_s[m_i])))
            {
                return fail("leading zero in number");
            }
        }
        else if (!digits())
        {
            m_i = start;
            return fail("unexpected character");
        }

        if (eat('.') && !digits())
        {
            return fail("digits expected after '.'");
        }

        if (m_i < m_s.size() && (m_s[m_i] == 'e' || m_s[m_i] == 'E'))
        {
            ++m_i;

            if (!eat('+'))
            {
                eat('-');
            }

            if (!digits())
            {
                return fail("digits expected in exponent");
            }
        }

        double d = 0;

        if (!Decimal::read(m_s.data() + start, m_s.data() + m_i, &d))
        {
            m_i = start;
            return fail("number out of range");
        }

        return Json(d);
    }

    bool digits()
    {
        const std::size_t start = m_i;

        while (m_i < m_s.size() && std::isdigit(static_cast<unsigned char>(m_s[m_i])))
        {
            ++m_i;
        }

        return m_i > start;
    }

    bool hex4(unsigned* out)
    {
        if (m_i + 4 > m_s.size())
        {
            return false;
        }

        unsigned v = 0;

        for (int k = 0; k < 4; ++k)
        {
            const char c = m_s[m_i + k];
            v <<= 4;

            if (c >= '0' && c <= '9')
            {
                v |= unsigned(c - '0');
            }
            else if (c >= 'a' && c <= 'f')
            {
                v |= unsigned(c - 'a' + 10);
            }
            else if (c >= 'A' && c <= 'F')
            {
                v |= unsigned(c - 'A' + 10);
            }
            else
            {
                return false;
            }
        }

        m_i += 4;
        *out = v;
        return true;
    }

    static void appendUtf8(std::string& s, unsigned cp)
    {
        if (cp < 0x80)
        {
            s += char(cp);
        }
        else if (cp < 0x800)
        {
            s += char(0xC0 | (cp >> 6));
            s += char(0x80 | (cp & 0x3F));
        }
        else if (cp < 0x10000)
        {
            s += char(0xE0 | (cp >> 12));
            s += char(0x80 | ((cp >> 6) & 0x3F));
            s += char(0x80 | (cp & 0x3F));
        }
        else
        {
            s += char(0xF0 | (cp >> 18));
            s += char(0x80 | ((cp >> 12) & 0x3F));
            s += char(0x80 | ((cp >> 6) & 0x3F));
            s += char(0x80 | (cp & 0x3F));
        }
    }

    // One UTF-8 sequence at the cursor: well-formed, shortest form, no surrogates, at most U+10FFFF.
    bool copyUtf8(std::string& out)
    {
        const unsigned char c = static_cast<unsigned char>(m_s[m_i]);
        int extra = 0;
        unsigned cp = 0, min = 0;

        if (c >= 0xC2 && c <= 0xDF)
        {
            extra = 1;
            cp = c & 0x1F;
            min = 0x80;
        }
        else if (c >= 0xE0 && c <= 0xEF)
        {
            extra = 2;
            cp = c & 0x0F;
            min = 0x800;
        }
        else if (c >= 0xF0 && c <= 0xF4)
        {
            extra = 3;
            cp = c & 0x07;
            min = 0x10000;
        }
        else
        {
            return false;
        }

        if (m_i + 1 + extra > m_s.size())
        {
            return false;
        }

        for (int k = 1; k <= extra; ++k)
        {
            const unsigned char cc = static_cast<unsigned char>(m_s[m_i + k]);

            if ((cc & 0xC0) != 0x80)
            {
                return false;
            }

            cp = (cp << 6) | (cc & 0x3F);
        }

        if (cp < min || cp > 0x10FFFF || (cp >= 0xD800 && cp <= 0xDFFF))
        {
            return false;
        }

        out.append(m_s.substr(m_i, 1 + extra));
        m_i += 1 + extra;
        return true;
    }

    std::optional<std::string> string()
    {
        ++m_i; // opening quote

        std::string out;
        while (m_i < m_s.size())
        {
            const unsigned char c = static_cast<unsigned char>(m_s[m_i]);

            if (c == '"')
            {
                ++m_i;
                return out;
            }

            if (c < 0x20)
            {
                fail("control character in string");
                return std::nullopt;
            }

            if (c == '\\')
            {
                if (!escape(out))
                {
                    return std::nullopt;
                }
            }
            else if (c < 0x80)
            {
                out += char(c);
                ++m_i;
            }
            else if (!copyUtf8(out))
            {
                fail("invalid UTF-8");
                return std::nullopt;
            }
        }

        fail("unterminated string");
        return std::nullopt;
    }

    bool escape(std::string& out)
    {
        ++m_i;

        if (m_i >= m_s.size())
        {
            fail("unterminated escape");
            return false;
        }

        const char e = m_s[m_i++];
        switch (e)
        {
        case '"':
            out += '"';
            return true;
        case '\\':
            out += '\\';
            return true;
        case '/':
            out += '/';
            return true;
        case 'b':
            out += '\b';
            return true;
        case 'f':
            out += '\f';
            return true;
        case 'n':
            out += '\n';
            return true;
        case 'r':
            out += '\r';
            return true;
        case 't':
            out += '\t';
            return true;
        case 'u':
            return unicodeEscape(out);
        default:
            --m_i;
            fail("invalid escape");
            return false;
        }
    }

    bool unicodeEscape(std::string& out)
    {
        unsigned cp = 0;

        if (!hex4(&cp))
        {
            fail("invalid \\u escape");
            return false;
        }

        if (cp >= 0xDC00 && cp <= 0xDFFF)
        {
            fail("lone low surrogate");
            return false;
        }

        if (cp >= 0xD800 && cp <= 0xDBFF)
        {
            unsigned lo = 0;

            if (!(eat('\\') && eat('u') && hex4(&lo)) || lo < 0xDC00 || lo > 0xDFFF)
            {
                fail("lone high surrogate");
                return false;
            }

            cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00);
        }

        appendUtf8(out, cp);
        return true;
    }

    std::optional<Json> array(int depth)
    {
        if (depth >= m_opt.maxDepth)
        {
            return fail("nesting too deep");
        }

        ++m_i;
        Json::Array items;
        skipSpace();

        if (eat(']'))
        {
            return Json(std::move(items));
        }

        for (;;)
        {
            skipSpace();
            auto v = value(depth + 1);

            if (!v)
            {
                return std::nullopt;
            }

            items.push_back(std::move(*v));
            skipSpace();

            if (eat(']'))
            {
                return Json(std::move(items));
            }

            if (!eat(','))
            {
                return fail("expected ',' or ']'");
            }
        }
    }

    std::optional<Json> object(int depth)
    {
        if (depth >= m_opt.maxDepth)
        {
            return fail("nesting too deep");
        }

        ++m_i;
        Json::Object members;
        skipSpace();

        if (eat('}'))
        {
            return Json(std::move(members));
        }

        for (;;)
        {
            skipSpace();

            if (m_i >= m_s.size() || m_s[m_i] != '"')
            {
                return fail("expected a string key");
            }

            auto key = string();

            if (!key)
            {
                return std::nullopt;
            }

            skipSpace();

            if (!eat(':'))
            {
                return fail("expected ':'");
            }

            skipSpace();
            auto v = value(depth + 1);

            if (!v)
            {
                return std::nullopt;
            }

            if (m_opt.refuseDuplicateKeys && members.contains(*key))
            {
                return fail("duplicate key");
            }

            members[*key] = std::move(*v);
            skipSpace();

            if (eat('}'))
            {
                return Json(std::move(members));
            }

            if (!eat(','))
            {
                return fail("expected ',' or '}'");
            }
        }
    }

    std::string_view m_s;
    Json::ParseOptions m_opt;
    std::size_t m_i = 0;
    std::string m_err;
    std::size_t m_errAt = 0;
};

// Serializer: appends to one string.
class Writer
{
public:
    Writer(std::string& out, int indent, bool openEmpty = false)
        : m_out(out),
          m_indent(indent),
          m_openEmpty(openEmpty)
    {}

    void write(const Json& v, int level)
    {
        switch (v.type())
        {
        case Json::Type::Null:
            m_out += "null";
            break;
        case Json::Type::Bool:
            m_out += v.asBool() ? "true" : "false";
            break;
        case Json::Type::Number:
            number(v.asNumber());
            break;
        case Json::Type::String:
            string(v.asString());
            break;
        case Json::Type::Array:
            array(v.array(), level);
            break;
        case Json::Type::Object:
            object(v.object(), level);
            break;
        }
    }

private:
    void newline(int level)
    {
        if (m_indent < 0)
        {
            return;
        }

        m_out += '\n';
        m_out.append(static_cast<std::size_t>(level * m_indent), ' ');
    }

    void number(double d)
    {
        if (!std::isfinite(d))
        {
            m_out += "null";
            return;
        }

        char buf[40];
        const bool whole = d == std::floor(d) && std::fabs(d) < 1e15;
        m_out.append(buf, whole ? std::to_chars(buf, buf + sizeof buf, static_cast<std::int64_t>(d)).ptr
                                : Decimal::write(d, buf, buf + sizeof buf));
    }

    void string(const std::string& s)
    {
        m_out += '"';

        for (const unsigned char c : s)
        {
            switch (c)
            {
            case '"':
                m_out += "\\\"";
                break;
            case '\\':
                m_out += "\\\\";
                break;
            case '\n':
                m_out += "\\n";
                break;
            case '\r':
                m_out += "\\r";
                break;
            case '\t':
                m_out += "\\t";
                break;
            case '\b':
                m_out += "\\b";
                break;
            case '\f':
                m_out += "\\f";
                break;
            default:
                if (c < 0x20)
                {
                    char b[8];
                    std::snprintf(b, sizeof b, "\\u%04x", c);
                    m_out += b;
                }
                else
                {
                    m_out += char(c);
                }
            }
        }

        m_out += '"';
    }

    void array(const Json::Array& a, int level)
    {
        if (a.empty())
        {
            m_out += '[';

            if (m_openEmpty)
            {
                newline(level);
            }

            m_out += ']';
            return;
        }

        m_out += '[';

        for (std::size_t i = 0; i < a.size(); ++i)
        {
            if (i)
            {
                m_out += ',';
            }

            newline(level + 1);
            write(a[i], level + 1);
        }

        newline(level);
        m_out += ']';
    }

    void object(const Json::Object& o, int level)
    {
        if (o.empty())
        {
            m_out += '{';

            if (m_openEmpty)
            {
                newline(level);
            }

            m_out += '}';
            return;
        }

        m_out += '{';

        bool first = true;
        for (const auto& [key, val] : o)
        {
            if (!first)
            {
                m_out += ',';
            }

            first = false;
            newline(level + 1);
            string(key);
            m_out += m_indent < 0 ? ":" : ": ";
            write(val, level + 1);
        }

        newline(level);
        m_out += '}';
    }

    std::string& m_out;
    int m_indent;
    bool m_openEmpty;
};

} // namespace

const Json* Json::Object::find(std::string_view key) const
{
    const auto it = std::lower_bound(m_entries.begin(), m_entries.end(), key,
                                     [](const Entry& e, std::string_view k)
                                     {
                                         return e.first < k;
                                     });
    return it != m_entries.end() && it->first == key ? &it->second : nullptr;
}

std::vector<Json::Object::Entry>::iterator Json::Object::lower(std::string_view key)
{
    return std::lower_bound(m_entries.begin(), m_entries.end(), key,
                            [](const Entry& e, std::string_view k)
                            {
                                return e.first < k;
                            });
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

    const double d = std::get<double>(m_v);
    return std::fabs(d) < 9.2e18 ? static_cast<std::int64_t>(d) : def;
}

std::optional<std::int64_t> Json::integer() const
{
    if (!isNumber())
    {
        return std::nullopt;
    }

    const double d = std::get<double>(m_v);

    if (d != std::floor(d) || std::fabs(d) >= 9.2e18)
    {
        return std::nullopt;
    }

    return static_cast<std::int64_t>(d);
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
    const Json* v = isObject() ? object().find(key) : nullptr;
    return v ? *v : kNull;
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
