#include "updraft/base/BuildVersion.h"

namespace updraft::base
{

const char* BuildVersion::text()
{
    return UPDRAFT_BUILD_VERSION_TEXT;
}

std::string BuildVersion::line(const std::string& program)
{
    return program + " " + text();
}

} // namespace updraft::base
