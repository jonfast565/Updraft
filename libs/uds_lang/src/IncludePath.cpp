#include "IncludePath.h"

#include "updraft/base/Text.h"

namespace updraft::uds
{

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

} // namespace updraft::uds
