#include "LanguageText.h"
#include "PlatformName.h"
#include "updraft/base/Text.h"
#include "updraft/script_text/ScriptLanguageDef.h"

namespace updraft::fleet
{

using base::Text;
using Def = ScriptLanguageDef;

namespace
{

const PlatformName kPlatforms[] =
{
    {
        "macos",
        "macOS"
    },
    {
        "linux",
        "Linux"
    },
    {
        "windows",
        "Windows"
    },
    {
        "haiku",
        "Haiku"
    },
    {
        "windows9x",
        "Windows 3.1 to 8.1 (old client)"
    },
    {
        "macosx",
        "old Mac OS X"
    },
    {
        "macos9",
        "Mac OS 9"
    }
};

}

bool Def::runsOn(std::string_view os) const
{
    return LanguageText::has(platforms, os.substr(0, os.find('-')));
}

std::string Def::platformNames() const
{
    std::vector<std::string> out;

    for (const PlatformName& p : kPlatforms)
    {
        if (LanguageText::has(platforms, p.id))
        {
            out.push_back(p.name);
        }
    }

    return Text::join(out, ", ");
}

} // namespace updraft::fleet
