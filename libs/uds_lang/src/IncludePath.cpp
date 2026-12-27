#include "IncludePath.h"

#include "updraft/base/Text.h"

namespace updraft::uds
{

std::string IncludePath::folderOf(const std::string& file)
{
    const std::size_t slash = file.rfind('/');

    if (slash == std::string::npos)
    {
        return ".";
    }

    return slash == 0 ? "/" : file.substr(0, slash);
}

bool IncludePath::isAbsolute(const std::string& p)
{
    if (!p.empty() && p[0] == '/')
    {
        return true;
    }

#ifdef _WIN32
    return p.size() >= 2 && std::isalpha(static_cast<unsigned char>(p[0])) && p[1] == ':';
#else
    return false;
#endif
}

std::string IncludePath::clean(const std::string& path)
{
    if (path.empty())
    {
        return path;
    }

    const bool abs = path[0] == '/';
    std::vector<std::string> parts;

    for (const std::string& p : base::Text::split(path, '/'))
    {
        if (p.empty() || p == ".")
        {
            continue;
        }

        if (p == ".." && !parts.empty() && parts.back() != "..")
        {
            parts.pop_back();
            continue;
        }

        if (p == ".." && abs && parts.empty())
        {
            continue; // nothing above the root
        }

        parts.push_back(p);
    }

    const std::string joined = base::Text::join(parts, "/");

    if (abs)
    {
        return "/" + joined;
    }

    return joined.empty() ? "." : joined;
}

} // namespace updraft::uds
