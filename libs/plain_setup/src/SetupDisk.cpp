#include "updraft/plain_setup/SetupDisk.h"

#include <algorithm>

namespace updraft::plain_setup
{

bool SetupDisk::makeFolders(const std::string& in, const std::string& path, std::vector<std::string>* made)
{
    for (std::size_t at = 0; at < path.size();)
    {
        const std::size_t slash = std::min(path.find('/', at), path.size());
        const std::string folder = join(in, path.substr(0, slash));

        at = slash + 1;

        if (kind(folder) == Kind::Folder)
        {
            continue;
        }

        if (!makeFolder(folder))
        {
            return false;
        }

        if (made)
        {
            made->push_back(folder);
        }
    }

    return true;
}

bool SetupDisk::removeTree(const std::string& path)
{
    const Kind what = kind(path);
    bool all = true;

    if (what == Kind::Nothing)
    {
        return true;
    }

    if (what == Kind::Folder)
    {
        for (const std::string& name : names(path))
        {
            all = removeTree(join(path, name)) && all;
        }
    }

    if (all && (what == Kind::Folder ? removeFolder(path) : removeFile(path)))
    {
        return true;
    }

    removeLater(path); // what is in it was told before
    return false;
}

} // namespace updraft::plain_setup
