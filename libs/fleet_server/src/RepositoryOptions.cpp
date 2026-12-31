#include "RepositoryOptions.h"

#include "updraft/base/Text.h"

using updraft::base::Text;

bool RepositoryOptions::limitFrom(const std::string& gib, RepositoryOptions* o)
{
    std::int64_t n = 0;

    if (!Text::toInt64(gib, &n) || n < 1 || n > 1024 * 1024)
    {
        return false;
    }

    o->limit = n << 30;
    return true;
}

std::string RepositoryOptions::problem(const RepositoryOptions& o, const std::string& updates,
                                       const std::string& rootFile)
{
    return o.on && (updates.empty() || rootFile.empty())
               ? "updates-upload needs updates, the folder it fills, and root, which says whose releases count"
               : "";
}
