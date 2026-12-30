#include "RiscOsPaths.h"

#include "updraft/base/Text.h"

#include <algorithm>

namespace updraft::base
{

std::string RiscOsPaths::folderOf(std::string_view path) const
{
    const std::size_t cut = path.rfind('.');

    return cut == std::string_view::npos || isTop(path) ? std::string() : std::string(path.substr(0, cut));
}

std::string RiscOsPaths::nameOf(std::string_view path) const
{
    if (isTop(path))
    {
        return {};
    }

    std::string name = swapped(path.substr(path.rfind('.') + 1));

    std::replace(name.begin(), name.end(), kHardSpace, ' ');
    return name;
}

bool RiscOsPaths::absolute(std::string_view path) const
{
    const std::size_t top = topLength(path);

    if (top == 0 || top == path.size())
    {
        return top != 0;
    }

    const std::vector<std::string> parts = Text::split(path.substr(top + 1), '.');

    const auto good = [](const std::string& part)
    {
        return usable(part, "/*");
    };

    return std::all_of(parts.begin(), parts.end(), good);
}

std::string RiscOsPaths::problemOf(std::string_view name) const
{
    // Tried on RISC OS 5.30: it cuts a longer name to this, and one with a space at the space, and says nothing.
    constexpr std::size_t kLongest = 255;
    if (name.size() > kLongest)
    {
        return "is too long for this system";
    }

    // A hard space would come back as a plain one.
    const bool good = usable(name, ". ") && name.find(kHardSpace) == std::string_view::npos;

    return good ? "" : "cannot be a file's name on RISC OS";
}

std::string RiscOsPaths::fromScript(std::string_view path) const
{
    std::vector<std::string> parts = Text::split(path.substr(path.rfind('/', 0) == 0 ? 1 : 0), '/');

    for (std::string& part : parts)
    {
        const bool top = &part == &parts.front() && isTop(part);
        if (!top)
        {
            part = Text::replaceAll(swapped(part), " ", "\xC2\xA0");
        }
    }

    return Text::join(parts, ".");
}

std::string RiscOsPaths::toScript(std::string_view path) const
{
    const std::size_t top = topLength(path);

    return "/" + std::string(path.substr(0, top)) + Text::replaceAll(swapped(path.substr(top)), "\xC2\xA0", " ");
}

std::string RiscOsPaths::ownName(std::string_view name) const
{
    std::string own = swapped(name);

    std::replace(own.begin(), own.end(), ' ', kHardSpace);
    return own;
}

std::size_t RiscOsPaths::topLength(std::string_view path)
{
    const std::size_t root = path.find('$');
    const std::size_t colon = path.find(':');

    if (root == std::string_view::npos || colon >= root || !usable(path.substr(0, colon), "#"))
    {
        return 0;
    }

    const std::string_view disc = path.substr(colon, root - colon); // ":" or "::Disc."
    const bool named =
        disc.size() > 3 && disc[1] == ':' && disc.back() == '.' && usable(disc.substr(2, disc.size() - 3));
    const bool ends = root + 1 == path.size() || path[root + 1] == '.';

    return ends && (named || disc == ":") ? root + 1 : 0;
}

bool RiscOsPaths::usable(std::string_view part, std::string_view butAlso)
{
    const auto good = [butAlso](char c)
    {
        const auto code = static_cast<unsigned char>(c);
        const bool special = std::string_view(" \"#$%&*./:<>@\\^|").find(c) != std::string_view::npos;

        return code >= 0x20 && code != 0x7f && (!special || butAlso.find(c) != std::string_view::npos);
    };

    return !part.empty() && std::all_of(part.begin(), part.end(), good);
}

std::string RiscOsPaths::swapped(std::string_view text)
{
    std::string out(text);

    for (char& c : out)
    {
        if (c == '.' || c == '/')
        {
            c = c == '.' ? '/' : '.';
        }
    }

    return out;
}

} // namespace updraft::base
