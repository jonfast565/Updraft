#include "updraft/uds/Target.h"

#include "updraft/base/Crypto.h"
#include "updraft/base/Sha256.h"
#include "updraft/uds/Program.h"

#include <algorithm>
#include <cstdlib>
#include <map>
#include <set>

namespace updraft::uds
{

std::optional<Target> Target::parse(std::string_view id)
{
    const std::size_t dash = id.find('-');

    if (dash == std::string_view::npos || id.find('-', dash + 1) != std::string_view::npos)
    {
        return std::nullopt;
    }

    const std::string_view os = id.substr(0, dash);
    const std::string_view arch = id.substr(dash + 1);

    static constexpr std::string_view kOld[] =
    {
        "windows9x-x86", "windowsnt-x86", "macosx-x86", "macosx-ppc", "macos9-ppc", "macos9-m68k",
        "riscos-arm"
    };

    if (std::find(std::begin(kOld), std::end(kOld), id) != std::end(kOld))
    {
        return Target
        {
            Program::family(id),
            std::string(arch),
            std::string(os)
        };
    }

    if (os != "windows" && os != "macos" && os != "linux" && os != "haiku")
    {
        return std::nullopt;
    }

    if (arch != "x64" && arch != "arm64" && arch != "x86")
    {
        return std::nullopt;
    }

    return Target
    {
        std::string(os),
        std::string(arch)
    };
}

} // namespace updraft::uds
