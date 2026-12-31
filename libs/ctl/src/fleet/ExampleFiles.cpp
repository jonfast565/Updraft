#include "ExampleFiles.h"

#include "fleet/FleetVerb.h"
#include "updraft/base/Fs.h"

#include <string>
#include <utility>
#include <vector>

int ExampleFiles::write(const std::string& dir, const std::vector<std::pair<std::string, std::string>>& files)
{
    std::string why;

    if (!updraft::base::Fs::makeDirs(dir, &why))
    {
        return FleetVerb::fail("cannot create " + dir + ": " + why);
    }

    for (const auto& [name, text] : files)
    {
        if (updraft::base::Fs::existsAny(dir + "/" + name))
        {
            return FleetVerb::fail(dir + "/" + name + " already exists; nothing was written");
        }
    }

    for (const auto& [name, text] : files)
    {
        if (!updraft::base::Fs::writeFileAtomic(dir + "/" + name, text, &why))
        {
            return FleetVerb::fail(why);
        }
    }

    return FleetVerb::kOk;
}
