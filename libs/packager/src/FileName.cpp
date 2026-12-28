#include "updraft/packager/FileName.h"

#include "Token.h"
#include "updraft/base/Text.h"
#include "updraft/base/Version.h"

#include <algorithm>
#include <string_view>
#include <vector>

namespace updraft::packager
{

using base::Text;

std::string FileName::withoutEndings(std::string name)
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

FileName::Parts FileName::split(const std::string& fileName)
{
    std::string text = Text::replaceAll(withoutEndings(fileName), "x86_64", "x64");

    const auto matches = [](char c)
    {
        return c == '_' || c == '-' || c == '(' || c == ')' || c == '+';
    };

    std::ranges::replace_if(text, matches, ' ');

    Parts parts;
    std::vector<std::string> name;
    std::vector<std::string> words = Text::split(text, ' ');

    std::erase(words, std::string());

    bool versionOver = false;
    for (const std::string& t : words)
    {
        const std::string lower = Text::lower(t);

        if (const std::string arch = Token::arch(lower); !arch.empty())
        {
            parts.arch = arch;
            versionOver = !parts.version.empty();
            continue;
        }

        if (Token::filler(lower))
        {
            versionOver = !parts.version.empty();
            continue;
        }

        const bool leads = name.empty() && words.size() > 1 && Token::number(t); // the 7 of 7-Zip
        if (parts.version.empty() && !leads && Token::startsVersion(t))
        {
            parts.version = t;
            continue;
        }

        // "FCC_16_200": numbers that follow belong to it, unless it was written with dots already
        if (!parts.version.empty() && !versionOver && Token::number(t) && !Text::contains(parts.version, "."))
        {
            parts.version += "." + t;
            versionOver = true;
            continue;
        }

        if (parts.version.empty())
        {
            name.push_back(t);
        }

        versionOver = !parts.version.empty();
    }

    parts.name = Text::join(name, " ");

    if (!parts.version.empty() && !Token::digit(parts.version.front()))
    {
        parts.version.erase(0, 1);
    }

    while (!parts.version.empty() && parts.version.back() == '.')
    {
        parts.version.pop_back();
    }

    return parts;
}

FileName::Version FileName::version(const std::string& text)
{
    std::string trimmed = Text::trimmed(text);

    if (!trimmed.empty() && (trimmed.front() == 'v' || trimmed.front() == 'V'))
    {
        trimmed.erase(0, 1);
    }

    if (const auto version = base::Version::parse(trimmed))
    {
        return { version->toString(), false };
    }

    std::vector<std::string> numbers;
    std::size_t i = 0;

    while (i < trimmed.size() && Token::digit(trimmed[i]))
    {
        std::size_t end = i;

        while (end < trimmed.size() && Token::digit(trimmed[end]))
        {
            ++end;
        }

        const std::size_t first = std::min(trimmed.find_first_not_of('0', i), end - 1); // 07 is 7

        numbers.push_back(trimmed.substr(first, end - first));
        i = end;

        if (i + 1 < trimmed.size() && (trimmed[i] == '.' || trimmed[i] == ',') && Token::digit(trimmed[i + 1]))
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

    Version version;

    const auto matches = [](const std::string& n)
    {
        return n != "0";
    };

    version.cut = numbers.size() > 3 && std::any_of(numbers.begin() + 3, numbers.end(), matches);
    numbers.resize(3, "0");

    std::string rest = trimmed.substr(i); // "2.0b1", "2.0-rc1": something before 2.0

    if (!rest.empty() && rest.front() == '-')
    {
        rest.erase(0, 1);
    }

    const std::string plainText = Text::join(numbers, ".");
    const bool early =
        !rest.empty() && Token::letter(rest.front()) && !version.cut && base::Version::parse(plainText + "-" + rest);

    version.text = early ? plainText + "-" + rest : plainText;

    if (!base::Version::parse(version.text))
    {
        return {}; // a number no version can hold
    }

    return version;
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
