#include "updraft/legacy/Paths.h"

#include "updraft/base/Text.h"
#include "updraft/base/Url.h"
#include "updraft/bundle/BundlePack.h"

#include <algorithm>
#include <vector>

namespace updraft::legacy
{

using base::Text;

bool Paths::pattern(std::string_view path) const
{
    const std::string folder = folderOf(path);
    const std::string name = nameOf(path);

    const auto good = [this](char c)
    {
        return static_cast<unsigned char>(c) >= 0x20 && c != 0x7f &&
               (style() == Style::Posix || static_cast<unsigned char>(c) < 0x7f);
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
    const std::string lower = Text::lower(join(folder, ""));
    const std::string text = Text::lower(join(other, ""));

    return lower.compare(0, text.size(), text) == 0;
}

bool Paths::validName(std::string_view name)
{
    const auto plain = [](char c)
    {
        return static_cast<unsigned char>(c) < 0x80;
    };

    // Windows refuses the most.
    return std::all_of(name.begin(), name.end(), plain) &&
           base::PathBuilder::of(Style::Windows).problemOf(name).empty();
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

    if (server && !m_builder->hasServers())
    {
        return fail("source.url cannot name a server on this system: mount the folder first");
    }

    const bool top = !server && !parts.empty() && m_builder->isTop(parts[0]);

    const auto usable = [this](const std::string& name)
    {
        return validName(name) && m_builder->problemOf(name).empty();
    };

    if (!std::all_of(parts.begin() + (top ? 1 : 0), parts.end(), usable))
    {
        return fail("source.url has a folder name this system cannot use");
    }

    if (!server && !top && !m_builder->topNeeded().empty())
    {
        *why = "source.url needs " + std::string(m_builder->topNeeded());

        return std::nullopt;
    }

    std::string first = server ? "\\\\" + url->host() : std::string(m_builder->root());

    if (first.empty())
    {
        if (parts.empty())
        {
            return fail("source.url names no folder");
        }

        first = parts.front();
        parts.erase(parts.begin());
    }

    return m_builder->build(first, parts);
}

} // namespace updraft::legacy
