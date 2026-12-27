#include "SetupMaker.h"

#include "updraft/base/Fs.h"
#include "updraft/base/Text.h"
#include "updraft/packager/Program.h"

#include <algorithm>

namespace updraft::packager
{

std::optional<SetupMaker> SetupMaker::of(const std::string& path, const Program& p)
{
    const std::string says = base::Text::lower(p.name + " " + p.company);

    if (base::Text::contains(base::Fs::readPrefix(path, 4096).value_or(""), ".wixburn"))
    {
        return SetupMaker
        {
            "WiX setup program",
            { "/quiet", "/norestart" }
        };
    }

    if (base::Text::contains(says, "installshield"))
    {
        return SetupMaker
        {
            "InstallShield setup program",
            {},
            true
        };
    }

    const auto wraps = [&says](const char* s)
    {
        return base::Text::contains(says, s);
    };

    if (std::ranges::any_of(std::vector<const char*>{ "self-extract", "cabinet", "winzip", "wextract", "sfx" }, wraps))
    {
        return SetupMaker
        {
            "Self-extracting program",
            {},
            true
        };
    }

    return soundsLikeSetup(path) ? std::optional(SetupMaker
    {
        "Setup program",
        {}
    }) : std::nullopt;
}

} // namespace updraft::packager
