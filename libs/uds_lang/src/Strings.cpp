#include "updraft/uds/Strings.h"

#include "updraft/base/Text.h"
#include "updraft/base/Version.h"

#include <charconv>
#include <map>

namespace updraft::uds {

namespace {

bool isNameChar(char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_'; }

std::string upper(std::string_view s)
{
    std::string r(s);
    for (char &c : r) if (c >= 'a' && c <= 'z') c = char(c - 'a' + 'A');
    return r;
}

std::optional<char> escapeChar(char c)
{
    static const std::map<char, char> table = {{'n', '\n'}, {'r', '\r'}, {'t', '\t'}, {'"', '"'}, {'\'', '\''}, {'`', '`'}, {'\\', '\\'}};
    const auto it = table.find(c);
    return it == table.end() ? std::nullopt : std::optional<char>(it->second);
}

// The bytes of the UTF-8 character starting at `i` (for error messages).
std::string_view charAt(std::string_view s, size_t i)
{
    size_t n = 1;
    while (i + n < s.size() && (static_cast<unsigned char>(s[i + n]) & 0xC0) == 0x80) ++n;
    return s.substr(i, n);
}

using OnText = std::function<void(std::string_view)>;
using OnVar = std::function<bool(const std::string &, std::string *)>;

bool fail(std::string *error, std::string msg) { if (error) *error = std::move(msg); return false; }

// `$(NAME)` at s[i] == '$': on success `*end` is the index of ')'.
bool parenthesized(std::string_view s, size_t i, size_t *end, const OnVar &var, std::string *error)
{
    const size_t close = s.find(')', i + 2);
    if (close == std::string_view::npos || close == i + 2) return fail(error, "unterminated or empty $(...) reference");
    const std::string name = upper(s.substr(i + 2, close - i - 2));
    for (char ch : name)
        if (!isNameChar(ch)) return fail(error, "invalid variable name '" + name + "'");
    *end = close;
    return var(name, error);
}

// Walks the string; `onText` receives literal text, `var` receives variable names.
bool walk(std::string_view s, const OnText &onText, const OnVar &var, std::string *error)
{
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] != '$') { onText(s.substr(i, 1)); continue; }
        if (i + 1 >= s.size()) return fail(error, "stray '$' at end of string (use $$ for a literal $)");
        const char n = s[i + 1];
        if (n == '$') { onText("$"); ++i; continue; }
        if (n == '\\') {
            const auto e = i + 2 < s.size() ? escapeChar(s[i + 2]) : std::nullopt;
            if (!e) return fail(error, "invalid escape '$\\" + std::string(i + 2 < s.size() ? charAt(s, i + 2) : std::string_view()) + "'");
            onText(std::string_view(&*e, 1));
            i += 2;
            continue;
        }
        if (n == '(') {
            size_t end = 0;
            if (!parenthesized(s, i, &end, var, error)) return false;
            i = end;
            continue;
        }
        if (!isNameChar(n)) return fail(error, "stray '$' (use $$ for a literal $)");
        size_t j = i + 1;
        while (j < s.size() && isNameChar(s[j])) ++j;
        if (!var(upper(s.substr(i + 1, j - i - 1)), error)) return false;
        i = j - 1;
    }
    return true;
}

std::optional<long long> integer(std::string_view s)
{
    const std::string t = base::Text::trimmedUnicode(s);
    std::string_view v = t;
    if (v.size() > 1 && v.front() == '+' && v[1] != '-') v.remove_prefix(1);   // "+12" but not "+-1"
    long long n = 0;
    const auto [end, ec] = std::from_chars(v.data(), v.data() + v.size(), n);
    if (v.empty() || ec != std::errc() || end != v.data() + v.size()) return std::nullopt;
    return n;
}

bool byOp(std::string_view op, int cmp, std::string_view prefix, bool *known)
{
    static const std::map<std::string_view, std::function<bool(int)>> ops = {
        {"==", [](int c) { return c == 0; }}, {"!=", [](int c) { return c != 0; }}, {"<", [](int c) { return c < 0; }},
        {"<=", [](int c) { return c <= 0; }}, {">", [](int c) { return c > 0; }}, {">=", [](int c) { return c >= 0; }},
    };
    *known = false;
    if (op.substr(0, prefix.size()) != prefix) return false;
    const auto it = ops.find(op.substr(prefix.size()));
    if (it == ops.end()) return false;
    *known = true;
    return it->second(cmp);
}

} // namespace

bool Strings::validateInterpolation(std::string_view s, const std::function<bool(const std::string &)> &onVar, std::string *error)
{
    return walk(s, [](std::string_view) {}, [&](const std::string &name, std::string *err) {
        return onVar(name) || fail(err, "undefined variable $" + name);
    }, error);
}

std::optional<std::string> Strings::interpolate(std::string_view s, const Lookup &lookup, std::string *error)
{
    std::string out;
    out.reserve(s.size());
    const bool ok = walk(s, [&](std::string_view t) { out += t; }, [&](const std::string &name, std::string *err) {
        const auto v = lookup(name);
        if (!v) return fail(err, "undefined variable $" + name);
        out += *v;
        return true;
    }, error);
    return ok ? std::optional<std::string>(std::move(out)) : std::nullopt;
}

bool Strings::hasVariables(std::string_view s)
{
    bool found = false;
    walk(s, [](std::string_view) {}, [&](const std::string &, std::string *) { found = true; return true; }, nullptr);
    return found;
}

std::optional<std::string> Strings::unescapeLiteral(std::string_view s)
{
    return interpolate(s, [](const std::string &) { return std::nullopt; }, nullptr);
}

std::string Strings::normalizePath(std::string_view p) { return base::Text::replaceAll(p, "\\", "/"); }

bool Strings::compareValues(std::string_view op, std::string_view a, std::string_view b)
{
    const auto ia = integer(a), ib = integer(b);
    const int c = ia && ib ? (*ia < *ib ? -1 : (*ia > *ib ? 1 : 0)) : a.compare(b);
    bool known = false;
    return byOp(op, c < 0 ? -1 : (c > 0 ? 1 : 0), "", &known);
}

std::optional<bool> Strings::compareVersions(std::string_view op, std::string_view a, std::string_view b)
{
    const auto va = base::Version::parse(std::string(a));
    const auto vb = base::Version::parse(std::string(b));
    if (!va || !vb) return std::nullopt;
    bool known = false;
    const bool r = byOp(op, base::Version::compare(*va, *vb), "V", &known);
    return known ? std::optional<bool>(r) : std::nullopt;
}

} // namespace updraft::uds
