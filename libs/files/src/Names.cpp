#include "updraft/files/Names.h"

#include "updraft/base/Text.h"

#include <algorithm>
#include <array>

namespace updraft::files
{

using base::Text;

namespace
{

constexpr std::string_view kNotInWindows = "<>:\"|?*\\/";

} // namespace

bool Names::part(std::string_view name)
{
    if (name.empty() || name.size() > kName || name == "." || name == "..")
    {
        return false;
    }

    const auto bad = [](char c)
    {
        return static_cast<unsigned char>(c) < 0x20 || c == 0x7f || c == '/';
    };

    return std::ranges::none_of(name, bad) && Text::sanitizeUtf8(name) == name;
}

bool Names::parts(std::string_view path)
{
    while (true)
    {
        const std::size_t slash = path.find('/');

        if (!part(path.substr(0, slash)))
        {
            return false;
        }

        if (slash == std::string_view::npos)
        {
            return true;
        }

        path.remove_prefix(slash + 1);
    }
}

bool Names::drive(std::string_view path)
{
    const auto letter = [](char c)
    {
        return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z');
    };

    return path.size() >= 3 && letter(path[0]) && path[1] == ':' && path[2] == '/';
}

bool Names::absolute(std::string_view path)
{
    if (path.size() > kPath)
    {
        return false;
    }

    const std::size_t root = drive(path) ? 3 : path.starts_with('/') ? 1 : 0;

    return root > 0 && (path.size() == root || parts(path.substr(root)));
}

bool Names::relative(std::string_view path)
{
    return path.size() <= kPath && parts(path);
}

// "con.txt" is the console there, "a:b" a second content of "a", and "a." the same as "a".
bool Names::windowsPart(std::string_view name)
{
    static constexpr std::array<std::string_view, 4> kDevices{ "con", "prn", "aux", "nul" };

    if (!part(name) || name.find_first_of(kNotInWindows) != std::string_view::npos || name.back() == '.' ||
        name.back() == ' ')
    {
        return false;
    }

    std::string stem = Text::lower(name.substr(0, name.find('.')));

    while (!stem.empty() && stem.back() == ' ')
    {
        stem.pop_back();
    }

    const bool port =
        stem.size() == 4 && (stem.starts_with("com") || stem.starts_with("lpt")) && stem[3] >= '0' && stem[3] <= '9';

    return !port && std::ranges::find(kDevices, stem) == kDevices.end();
}

std::string Names::join(const std::string& folder, std::string_view name)
{
    return folder + (folder.ends_with('/') ? "" : "/") + std::string(name);
}

std::string Names::folderOf(const std::string& path)
{
    const std::size_t slash = path.rfind('/');

    if (slash == std::string::npos || slash + 1 == path.size())
    {
        return {};
    }

    const bool root = slash == 0 || (slash == 2 && drive(path));

    return path.substr(0, slash + (root ? 1 : 0));
}

std::string Names::last(const std::string& path)
{
    return path.substr(path.rfind('/') + 1);
}

std::string Names::folded(const std::string& path)
{
    std::string text = Text::lowerUnicode(Text::nfc(path));

    while (text.ends_with('/'))
    {
        text.pop_back();
    }

    return text;
}

bool Names::before(std::string_view a, std::string_view b)
{
    const auto digit = [](std::string_view s, std::size_t i)
    {
        return i < s.size() && s[i] >= '0' && s[i] <= '9';
    };

    const auto number = [&digit](std::string_view s, std::size_t* i)
    {
        while (digit(s, *i + 1) && s[*i] == '0')
        {
            ++*i;
        }

        const std::size_t from = *i;

        while (digit(s, *i))
        {
            ++*i;
        }

        return s.substr(from, *i - from);
    };

    std::size_t i = 0;
    std::size_t k = 0;

    while (i < a.size() && k < b.size())
    {
        if (digit(a, i) && digit(b, k))
        {
            const std::string_view x = number(a, &i);
            const std::string_view y = number(b, &k);
            if (x != y)
            {
                return x.size() != y.size() ? x.size() < y.size() : x < y;
            }

            continue;
        }

        if (a[i] != b[k])
        {
            return static_cast<unsigned char>(a[i]) < static_cast<unsigned char>(b[k]);
        }

        ++i;
        ++k;
    }

    return a.size() - i < b.size() - k || (a.size() - i == b.size() - k && a < b);
}

bool Names::holds(const std::string& folder, const std::string& path)
{
    const std::string a = folded(folder);
    const std::string b = folded(path);

    return b.starts_with(a) && (b.size() == a.size() || b[a.size()] == '/');
}

bool Names::touch(const std::string& a, const std::string& b)
{
    return holds(a, b) || holds(b, a);
}

std::string Names::tame(std::string_view name)
{
    std::string out = Text::sanitizeUtf8(name.substr(0, 200));

    for (char& c : out)
    {
        if (static_cast<unsigned char>(c) < 0x20 || c == 0x7f || kNotInWindows.find(c) != std::string_view::npos)
        {
            c = '_';
        }
    }

    while (!out.empty() && (out.back() == '.' || out.back() == ' '))
    {
        out.back() = '_';
    }

    return windowsPart(out) ? out : "_" + out;
}

} // namespace updraft::files
