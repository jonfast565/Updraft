#include "updraft/legacy/PackManFiles.h"

#include "updraft/base/Text.h"

#include <algorithm>

namespace updraft::legacy
{

using base::Text;

namespace
{

constexpr std::size_t kMostLines = 200000;
constexpr std::size_t kLongest = 1024; // of a line

} // namespace

std::vector<std::string> PackManFiles::lines(std::string_view text)
{
    std::vector<std::string> out;

    while (!text.empty() && out.size() <= kMostLines)
    {
        const std::size_t end = text.find('\n');

        const std::string line = Text::trimmed(std::string(text.substr(0, end)));
        if (!line.empty())
        {
            out.push_back(line);
        }

        text = end == std::string_view::npos ? std::string_view() : text.substr(end + 1);
    }

    return out;
}

bool PackManFiles::plain(std::string_view line)
{
    const auto control = [](char c)
    {
        return static_cast<unsigned char>(c) < ' ' && c != '\t';
    };

    return line.size() <= kLongest && std::none_of(line.begin(), line.end(), control);
}

std::optional<PackManFiles::Places> PackManFiles::readPaths(std::string_view text)
{
    Places out;

    for (const std::string& line : lines(text))
    {
        const std::size_t at = line.find('=');

        if (line[0] == '#')
        {
            continue;
        }

        const std::string name = Text::trimmed(line.substr(0, at));

        if (at == std::string::npos || name.empty() || !plain(line))
        {
            return std::nullopt;
        }

        const std::string path = Text::trimmed(line.substr(at + 1));

        if (path.empty())
        {
            return std::nullopt;
        }

        out[Text::lower(name)] = path;
    }

    return out;
}

std::optional<std::vector<std::string>> PackManFiles::readStatus(std::string_view text)
{
    static const std::vector<std::string> kGone = { "not-present", "removed" };

    static const std::vector<std::string> kThere =
    {
        "half-unpacked", "unpacked", "half-configured", "installed", "config-files"
    };

    std::vector<std::string> out;

    for (const std::string& line : lines(text))
    {
        const std::vector<std::string> parts = Text::split(line, '\t');

        const auto is = [&parts](const std::vector<std::string>& states)
        {
            return std::find(states.begin(), states.end(), parts[2]) != states.end();
        };

        if (parts.size() < 3 || parts[0].empty() || !plain(line) ||
            parts[0].find_first_of(".:/^<$") != std::string::npos)
        {
            return std::nullopt;
        }

        if (is(kThere))
        {
            out.push_back(parts[0]);
        }
        else if (!is(kGone))
        {
            return std::nullopt;
        }
    }

    return out;
}

std::optional<std::vector<std::string>> PackManFiles::readFiles(std::string_view text)
{
    std::vector<std::string> out;

    for (const std::string& line : lines(text))
    {
        if (!plain(line))
        {
            return std::nullopt;
        }

        if (line.back() != '.')
        {
            out.push_back(line);
        }
    }

    return out;
}

std::string PackManFiles::place(const Places& places, const std::string& file, const std::string& package)
{
    for (std::size_t end = file.size(); end != std::string::npos && end > 0; end = file.rfind('.', end - 1))
    {
        const auto found = places.find(Text::lower(file.substr(0, end)));
        if (found != places.end())
        {
            return Text::replaceAll(found->second, "@", package) + file.substr(end);
        }
    }

    return {};
}

bool PackManFiles::fail(const std::string& what)
{
    m_owners.clear();
    m_why = "PackMan's " + what + " can't be read";
    return false;
}

bool PackManFiles::add(const Reader& reader, const Places& places, const std::string& package)
{
    const std::string name = "Info." + package + ".Files";
    const auto text = reader.read(name);
    const auto files = text ? readFiles(*text) : std::nullopt;

    if (!files)
    {
        return fail(name);
    }

    std::map<std::string, std::string> folders; // asking the system once for each folder is quicker
    for (const std::string& file : *files)
    {
        const std::string path = place(places, file, package);
        const std::size_t leaf = path.rfind('.');

        if (path.empty() || leaf == std::string::npos)
        {
            return fail(name);
        }

        std::string& folder = folders[path.substr(0, leaf)];

        if (folder.empty() && (folder = reader.real(path.substr(0, leaf))).empty())
        {
            return fail(name);
        }

        m_owners[Text::lower(folder + path.substr(leaf))] = package;
    }

    return true;
}

bool PackManFiles::load(const Reader& reader)
{
    m_owners.clear();

    const auto status = reader.read("Status");
    const auto packages = status ? readStatus(*status) : std::nullopt;

    if (!packages)
    {
        return fail("Status");
    }

    const auto paths = reader.read("Paths");
    auto places = paths ? readPaths(*paths) : std::nullopt;

    if (!places)
    {
        return fail("Paths");
    }

    // Some packages of RISC OS 5.30 itself (Internet, PrintDefs) say !Boot, which Paths only knows as Boot.
    if (const auto boot = places->find("boot"); boot != places->end())
    {
        places->emplace("!boot", boot->second);
    }

    for (const std::string& package : *packages)
    {
        if (!add(reader, *places, package))
        {
            return false;
        }
    }

    m_why.clear();
    return true;
}

std::string PackManFiles::refusal(const std::string& path) const
{
    if (!m_why.empty())
    {
        return m_why + ", so " + path + " may belong to one of its packages";
    }

    const std::string wanted = Text::lower(path);
    auto found = m_owners.find(wanted);

    if (found == m_owners.end())
    {
        found = m_owners.lower_bound(wanted + ".");

        if (found == m_owners.end() || !found->first.starts_with(wanted + "."))
        {
            return {};
        }
    }

    return path + " belongs to the PackMan package " + found->second + ": change it with PackMan";
}

} // namespace updraft::legacy
