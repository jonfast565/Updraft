#include "WindowsNames.h"

#include "updraft/base/Text.h"
#include "updraft/plain_setup/SetupList.h"

#include <set>

namespace updraft::installers
{

using base::Text;

std::string WindowsNames::problem(const std::vector<PackedFile>& files)
{
    std::set<std::string> seen;
    for (const PackedFile& file : files)
    {
        if (file.in(PackedFile::Kind::Link))
        {
            return "it holds a link, which an installer for Windows can't carry: " + file.path;
        }

        if (const std::string why = plain_setup::SetupList::pathProblem(file.path); !why.empty())
        {
            return why + ": " + file.path;
        }

        if (!seen.insert(Text::lower(file.path)).second)
        {
            return "Windows takes two names for the same: " + file.path;
        }
    }

    return {};
}

} // namespace updraft::installers
