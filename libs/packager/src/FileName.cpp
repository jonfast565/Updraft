#include "updraft/packager/FileName.h"

#include "updraft/base/Text.h"
#include "updraft/base/Version.h"

#include <algorithm>
#include <map>
#include <string_view>
#include <vector>

namespace updraft::packager
{

using base::Text;

namespace
{

class Token
{
public:
    static bool digit(char c) { return c >= '0' && c <= '9'; }

    static bool letter(char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'); }

    static bool number(std::string_view s) { return !s.empty() && std::ranges::all_of(s, digit); }

    // 2.1.0, v2.1 or 2.0b1, but not "7zip" or "64bit"
    static bool startsVersion(std::string_view s)
    {
        if (!s.empty() && (s.front() == 'v' || s.front() == 'V'))
        {
            s.remove_prefix(1);
        }

        std::size_t n = 0;

        while (n < s.size() && (digit(s[n]) || s[n] == '.'))
        {
            ++n;
        }

        if (n == 0 || !digit(s.front()))
        {
            return false;
        }

        return n == s.size() || Text::contains(s.substr(0, n), ".");
    }

    static std::string arch(const std::string& lower)
    {
        static const std::map<std::string, std::string> known =
        {
            {
                "x64",
                "x64"
            },
            {
                "amd64",
                "x64"
            },
            {
                "win64",
                "x64"
            },
            {
                "64bit",
                "x64"
            },
            {
                "x86_64",
                "x64"
            },
            {
                "intel",
                "x64"
            },
            {
                "arm64",
                "arm64"
            },
            {
                "aarch64",
                "arm64"
            },
            {
                "x86",
                "x86"
            },
            {
                "i386",
                "x86"
            },
            {
                "i686",
                "x86"
            },
            {
                "win32",
                "x86"
            },
            {
                "32bit",
                "x86"
            }
        };

        const auto it = known.find(lower);
        return it == known.end() ? std::string() : it->second;
    }

    static bool filler(const std::string& lower)
    {
        static const std::vector<std::string> words =
        {
            "setup", "installer", "install", "macos", "osx", "mac", "windows", "win", "linux", "universal", "release",
            "final", "latest", "full"
        };

        return std::ranges::find(words, lower) != words.end();
    }
};

std::string withoutEndings(std::string name)
{
    static const std::vector<std::string> endings = { ".tar.gz", ".tar.bz2", ".tar.xz", ".tar.zst" };
    const std::string lower = Text::lower(name);
    for (const std::string& e : endings)
    {
        if (lower.size() > e.size() && lower.ends_with(e))
        {
            return name.substr(0, name.size() - e.size());
        }
    }

    const std::size_t dot = name.rfind('.');

    if (dot == std::string::npos || dot == 0 || name.size() - dot > 13)
    {
        return name;
    }

    const std::string_view ending = std::string_view(name).substr(dot + 1); // "Acme 2.1" has no ending
    return std::ranges::any_of(ending, Token::letter) ? name.substr(0, dot) : name;
}

} // namespace

FileName::Parts FileName::split(const std::string& fileName)
{
    std::string text = Text::replaceAll(withoutEndings(fileName), "x86_64", "x64");
    std::ranges::replace_if(
        text,
        [](char c)
        {
            return c == '_' || c == '-' || c == '(' || c == ')' || c == '+';
        },
        ' ');
    Parts p;
    std::vector<std::string> name, words = Text::split(text, ' ');
    std::erase(words, std::string());

    bool versionOver = false;
    for (const std::string& t : words)
    {
        const std::string lower = Text::lower(t);

        if (const std::string a = Token::arch(lower); !a.empty())
        {
            p.arch = a;
            versionOver = !p.version.empty();
            continue;
        }

        if (Token::filler(lower))
        {
            versionOver = !p.version.empty();
            continue;
        }

        const bool leads = name.empty() && words.size() > 1 && Token::number(t); // the 7 of 7-Zip
        if (p.version.empty() && !leads && Token::startsVersion(t))
        {
            p.version = t;
            continue;
        }

        // "FCC_16_200": numbers that follow belong to it, unless it was written with dots already
        if (!p.version.empty() && !versionOver && Token::number(t) && !Text::contains(p.version, "."))
        {
            p.version += "." + t;
            versionOver = true;
            continue;
        }

        if (p.version.empty())
        {
            name.push_back(t);
        }

        versionOver = !p.version.empty();
    }

    p.name = Text::join(name, " ");

    if (!p.version.empty() && !Token::digit(p.version.front()))
    {
        p.version.erase(0, 1);
    }

    while (!p.version.empty() && p.version.back() == '.')
    {
        p.version.pop_back();
    }

    return p;
}

FileName::Version FileName::version(const std::string& text)
{
    std::string s = Text::trimmed(text);

    if (!s.empty() && (s.front() == 'v' || s.front() == 'V'))
    {
        s.erase(0, 1);
    }

    if (const auto v = base::Version::parse(s))
    {
        return { v->toString(), false };
    }

    std::vector<std::string> numbers;
    std::size_t i = 0;

    while (i < s.size() && Token::digit(s[i]))
    {
        std::size_t end = i;

        while (end < s.size() && Token::digit(s[end]))
        {
            ++end;
        }

        const std::size_t first = std::min(s.find_first_not_of('0', i), end - 1); // 07 is 7
        numbers.push_back(s.substr(first, end - first));
        i = end;

        if (i + 1 < s.size() && (s[i] == '.' || s[i] == ',') && Token::digit(s[i + 1]))
        {
            ++i;
        }
        else
        {
            break;
        }
    }

    if (numbers.empty())
    {
        return {};
    }

    Version v;
    v.cut = numbers.size() > 3 && std::any_of(numbers.begin() + 3, numbers.end(),
                                              [](const std::string& n)
                                              {
                                                  return n != "0";
                                              });
    numbers.resize(3, "0");
    std::string rest = s.substr(i); // "2.0b1", "2.0-rc1": something before 2.0

    if (!rest.empty() && rest.front() == '-')
    {
        rest.erase(0, 1);
    }

    const std::string plainText = Text::join(numbers, ".");
    const bool early =
        !rest.empty() && Token::letter(rest.front()) && !v.cut && base::Version::parse(plainText + "-" + rest);
    v.text = early ? plainText + "-" + rest : plainText;

    if (!base::Version::parse(v.text))
    {
        return {}; // a number no version can hold
    }

    return v;
}

std::string FileName::productId(const std::string& name)
{
    std::string id;

    for (const char c : Text::lower(name))
    {
        const bool keep = (c >= 'a' && c <= 'z') || Token::digit(c);
        if (keep)
        {
            id += c;
        }
        else if (!id.empty() && id.back() != '-')
        {
            id += '-';
        }
    }

    if (id.size() > 64)
    {
        id.resize(64);
    }

    while (!id.empty() && id.back() == '-')
    {
        id.pop_back();
    }

    return id;
}

bool FileName::isProductId(const std::string& id)
{
    const auto fits = [](char c)
    {
        return Token::letter(c) || Token::digit(c) || c == '-' || c == '_' || c == '.';
    };

    return !id.empty() && id.size() <= 64 && (Token::letter(id.front()) || Token::digit(id.front())) &&
           std::ranges::all_of(id, fits) && !Text::contains(id, "..");
}

std::string FileName::plain(const std::string& name)
{
    static constexpr std::string_view special = "\"$`'\\/:*?<>|;#%";
    std::string out;

    for (const char c : Text::sanitizeUtf8(name))
    {
        out += static_cast<unsigned char>(c) < 0x20 || c == 0x7f || special.find(c) != std::string_view::npos ? ' ' : c;
    }

    while (Text::contains(out, "  "))
    {
        out = Text::replaceAll(out, "  ", " ");
    }

    out = Text::trimmed(out);

    while (!out.empty() && (out.front() == '.' || out.front() == '-' || out.front() == ' '))
    {
        out.erase(0, 1); // hidden, or taken for an option
    }

    while (!out.empty() && (out.back() == '.' || out.back() == ' '))
    {
        out.pop_back(); // Windows drops these
    }

    return Text::leftUtf16(out, 80);
}

} // namespace updraft::packager
