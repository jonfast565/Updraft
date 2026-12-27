#include "updraft/legacy/Paths.h"

#include "updraft/base/Text.h"
#include "updraft/base/Url.h"
#include "updraft/bundle/BundlePack.h"

#include <algorithm>
#include <vector>

namespace updraft::legacy
{

using base::Text;

char Paths::separator() const
{
    if (m_style == Style::Windows)
    {
        return '\\';
    }

    return m_style == Style::Classic ? ':' : '/';
}

std::string Paths::join(std::string_view folder, std::string_view name) const
{
    std::string out(folder);

    if (out.empty() || out.back() != separator())
    {
        out += separator();
    }

    return out.append(name);
}

bool Paths::absolute(std::string_view path) const
{
    const std::vector<std::string> parts = Text::split(path, separator());

    if (std::find(parts.begin(), parts.end(), "..") != parts.end())
    {
        return false;
    }

    if (m_style == Style::Posix)
    {
        return path.size() > 1 && path.front() == '/';
    }

    if (m_style == Style::Windows)
    {
        return path.size() > 2 && ((path[1] == ':' && path[2] == '\\') || path.substr(0, 2) == "\\\\");
    }

    return parts.size() > 1 && std::none_of(parts.begin(), parts.end() - 1,
                                            [](const std::string& p)
                                            {
                                                return p.empty();
                                            }); // "::" goes up
}

std::string Paths::nameOf(std::string_view path) const
{
    return std::string(path.substr(path.rfind(separator()) + 1));
}

std::string Paths::folderOf(std::string_view path) const
{
    const std::size_t cut = path.rfind(separator());

    if (cut == std::string_view::npos)
    {
        return {};
    }

    const bool top = m_style == Style::Windows ? cut == 2 : m_style == Style::Posix && cut == 0;
    return std::string(path.substr(0, top ? cut + 1 : cut));
}

bool Paths::pattern(std::string_view path) const
{
    const std::string folder = folderOf(path), name = nameOf(path);
    const auto good = [this](char c)
    {
        return static_cast<unsigned char>(c) >= 0x20 && c != 0x7f &&
               (m_style == Style::Posix || static_cast<unsigned char>(c) < 0x7f);
    };

    if (path.size() > 1024 || !absolute(path) || name.empty() || name == "." ||
        folder.find_first_of("*?") != std::string::npos)
    {
        return false;
    }

    return std::all_of(path.begin(), path.end(), good);
}

bool Paths::matches(std::string_view pattern, std::string_view name) const
{
    return bundle::BundlePack::matches(Text::lower(pattern), Text::lower(name));
}

bool Paths::within(std::string_view folder, std::string_view other) const
{
    const std::string a = Text::lower(join(folder, "")), b = Text::lower(join(other, ""));
    return a.compare(0, b.size(), b) == 0;
}

bool Paths::deviceName(std::string_view name)
{
    static constexpr std::string_view kDevices[] = { "con", "prn", "aux", "nul", "clock$" };
    const std::string stem = Text::lower(name.substr(0, name.find('.')));

    if (std::find(std::begin(kDevices), std::end(kDevices), stem) != std::end(kDevices))
    {
        return true;
    }

    const bool port = stem.size() == 4 && (stem.compare(0, 3, "com") == 0 || stem.compare(0, 3, "lpt") == 0);
    return port && stem[3] >= '0' && stem[3] <= '9';
}

bool Paths::validName(std::string_view name)
{
    static constexpr std::string_view kRefused = "/\\:*?\"<>|";

    if (name.empty() || name.size() > 200 || name.back() == '.' || name.back() == ' ' || name.front() == ' ')
    {
        return false;
    }

    const auto plain = [](char c)
    {
        return c >= 0x20 && c < 0x7f && kRefused.find(c) == std::string_view::npos;
    };

    return std::all_of(name.begin(), name.end(), plain) && !deviceName(name);
}

std::string Paths::extension(std::string_view name)
{
    const std::size_t dot = name.rfind('.');
    return dot == std::string_view::npos || dot == 0 ? std::string() : Text::lower(name.substr(dot));
}

std::optional<std::string> Paths::fromFileUrl(std::string_view text, std::string* why) const
{
    const auto fail = [why](const char* m)
    {
        *why = m;
        return std::nullopt;
    };

    const auto url = base::Url::parse(text);

    if (!url || url->scheme() != "file" || url->hasQuery() || url->hasFragment())
    {
        return fail("source.url must be a file: address, such as file:///D:/updates");
    }

    std::vector<std::string> parts;

    for (const std::string& p : Text::split(url->path(), '/'))
    {
        if (!p.empty())
        {
            parts.push_back(base::Url::percentDecode(p));
        }
    }

    const bool server = !url->host().empty() && url->host() != "localhost";

    if (server && m_style != Style::Windows)
    {
        return fail("source.url cannot name a server on this system: mount the folder first");
    }

    std::string out = server ? "\\\\" + url->host() : m_style == Style::Posix ? "/" : "";

    for (std::size_t i = 0; i < parts.size(); ++i)
    {
        const bool drive = m_style == Style::Windows && !server && i == 0 && parts[i].size() == 2 && parts[i][1] == ':';
        if (!drive && !validName(parts[i]))
        {
            return fail("source.url has a folder name this system cannot use");
        }

        out = i == 0 && !server ? out + parts[i] : join(out, parts[i]);
    }

    if (m_style == Style::Windows && !server && (parts.empty() || parts[0].size() != 2 || parts[0][1] != ':'))
    {
        return fail("source.url needs a drive, such as file:///D:/updates");
    }

    if (parts.empty() && m_style != Style::Posix)
    {
        return fail("source.url names no folder");
    }

    return out;
}

} // namespace updraft::legacy
