#include "updraft/mac_apps/SigningIdentity.h"

#include "updraft/base/Text.h"
#include "updraft/mac_apps/Tool.h"

#include <algorithm>
#include <iterator>

namespace updraft::mac_apps
{

using base::Text;

std::vector<std::string> SigningIdentity::all()
{
#ifdef __APPLE__
    base::Process::Options options;
    options.timeoutMs = 20000;

    const auto told = Tool::ask("/usr/bin/security", { "find-identity", "-v" }, options);

    return told.ok() ? read(told.output) : std::vector<std::string>();
#else
    return {};
#endif
}

// Lines like:  1) 0123...ABCD "Developer ID Installer: Acme (AB12CD34EF)"
std::vector<std::string> SigningIdentity::read(const std::string& toolOutput)
{
    std::vector<std::string> names;

    for (const std::string& line : Text::split(toolOutput, '\n'))
    {
        const auto from = line.find('"');
        const auto to = line.rfind('"');

        if (from == std::string::npos || to <= from + 1)
        {
            continue;
        }

        const std::string name = line.substr(from + 1, to - from - 1);
        if (name.starts_with("Developer ID ") && std::ranges::find(names, name) == names.end())
        {
            names.push_back(name);
        }
    }

    return names;
}

std::vector<std::string> SigningIdentity::of(For what, const std::vector<std::string>& names)
{
    const std::string kind = what == For::Package ? "Developer ID Installer: " : "Developer ID Application: ";
    std::vector<std::string> out;

    const auto isKind = [&kind](const std::string& name)
    {
        return name.starts_with(kind);
    };

    std::ranges::copy_if(names, std::back_inserter(out), isKind);
    return out;
}

std::string SigningIdentity::teamOf(const std::string& name)
{
    const auto open = name.rfind('(');

    return open != std::string::npos && name.ends_with(")") ? name.substr(open + 1, name.size() - open - 2)
                                                            : std::string();
}

std::string SigningIdentity::signImage(const std::string& image, const std::string& name)
{
    return Tool::run("/usr/bin/codesign", { "--force", "--timestamp", "--sign", name, image },
                     "the disk image cannot be signed");
}

} // namespace updraft::mac_apps
