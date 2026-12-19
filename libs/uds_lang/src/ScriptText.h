#pragma once
// Text rules of the uds compiler: how it reads, compares, cases and formats script text. They are the rules Qt's strings
// gave it before it was std C++, so a script compiles to the same program and messages as it always did.
#include "updraft/base/Text.h"

#include <algorithm>
#include <cstdint>
#include <initializer_list>
#include <string>
#include <string_view>
#include <vector>

namespace updraft::uds {

class ScriptText {
public:
    static std::string lower(std::string_view s) { return base::Text::lowerUnicode(s); }
    static std::string upper(std::string_view s) { return base::Text::upperUnicode(s); }
    static bool ieq(std::string_view a, std::string_view b) { return base::Text::equalsIgnoreCase(a, b); }
    static bool asciiLetter(char c) { return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z'); }
    static bool asciiDigit(char c) { return c >= '0' && c <= '9'; }

    // Text as the compiler takes it in: invalid UTF-8 as U+FFFD, a leading byte order mark dropped.
    static std::string read(std::string_view s)
    {
        std::string t = base::Text::sanitizeUtf8(s);
        if (t.starts_with("\xEF\xBB\xBF")) t.erase(0, 3);
        return t;
    }

    static std::vector<std::string> splitNonEmpty(std::string_view s, char sep)
    {
        std::vector<std::string> out;
        for (std::string &p : base::Text::split(s, sep))
            if (!p.empty()) out.push_back(std::move(p));
        return out;
    }
    static bool has(const std::vector<std::string> &list, std::string_view s) { return std::find(list.begin(), list.end(), s) != list.end(); }
    static bool hasIgnoreCase(const std::vector<std::string> &list, std::string_view s)
    {
        return std::any_of(list.begin(), list.end(), [&](const std::string &x) { return ieq(x, s); });
    }

    // %1..%9 of `format` replaced by `args` in one pass: an argument's own text is not scanned again.
    static std::string fmt(std::string_view format, std::initializer_list<std::string_view> args)
    {
        std::string out;
        out.reserve(format.size() + 32);
        for (std::size_t i = 0; i < format.size(); ++i) {
            const std::size_t k = i + 1 < format.size() && format[i] == '%' && format[i + 1] >= '1' && format[i + 1] <= '9'
                                      ? std::size_t(format[i + 1] - '1') : args.size();
            if (k < args.size()) {
                out += args.begin()[k];
                ++i;
                continue;
            }
            out += format[i];
        }
        return out;
    }
    static std::string num(std::int64_t n) { return std::to_string(n); }

    // Qt's chained arg(a) on text that holds user input already: every lowest-numbered %N (N of one or two digits, "%L"
    // allowed) is replaced, wherever it came from. Kept for the one message that has always been built this way.
    static std::string qtArg(std::string_view s, std::string_view a)
    {
        struct Escape { std::size_t at, len; int n; };
        std::vector<Escape> found;
        int lowest = 100;
        for (std::size_t i = 0; i < s.size(); ++i) {
            if (s[i] != '%') continue;
            std::size_t j = i + 1;
            if (j < s.size() && s[j] == 'L') ++j;
            if (j >= s.size() || !asciiDigit(s[j])) continue;
            int n = s[j++] - '0';
            if (j < s.size() && asciiDigit(s[j])) n = n * 10 + (s[j++] - '0');
            found.push_back({i, j - i, n});
            lowest = std::min(lowest, n);
            i = j - 1;
        }
        std::string out;
        std::size_t from = 0;
        for (const Escape &e : found) {
            if (e.n != lowest) continue;
            out.append(s.substr(from, e.at - from)).append(a);
            from = e.at + e.len;
        }
        return out.append(s.substr(from));
    }

    // Qt's string order: by UTF-16 code unit.
    static bool utf16Less(const std::string &a, const std::string &b) { return base::Text::toUtf16(a) < base::Text::toUtf16(b); }

    // QFileInfo::fileName and suffix(): after the last '/', and after the last '.' of that.
    static std::string fileName(std::string_view path)
    {
        const std::size_t s = path.rfind('/');
        return std::string(s == std::string_view::npos ? path : path.substr(s + 1));
    }
    static std::string suffix(std::string_view path)
    {
        const std::string n = fileName(path);
        const std::size_t d = n.rfind('.');
        return d == std::string::npos ? std::string() : n.substr(d + 1);
    }
};

} // namespace updraft::uds
