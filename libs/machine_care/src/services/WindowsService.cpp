#include "WindowsService.h"

#include <string>

namespace updraft::agent
{

std::string WindowsService::definition(const ServiceSpec& s) const
{
    return '"' + s.exePath + "\" --service --config \"" + s.configPath + '"';
}

} // namespace updraft::agent
