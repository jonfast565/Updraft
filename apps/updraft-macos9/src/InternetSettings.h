// +--------------------------------------------------------------------------------------------------+
// | File:        InternetSettings.h                                                                  |
// | Description: The web proxy of the Internet control panel ("Advanced", "Firewalls"), read through |
// |              Internet Config.                                                                    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/legacy/ProxySettings.h"

#include <cstddef>

namespace updraft::macos9
{

// The web proxy of the Internet control panel ("Advanced", "Firewalls"), read through Internet Config.
class InternetSettings
{
public:
    static legacy::ProxySettings proxies();

private:
    static std::string pascalText(const std::string& bytes, std::size_t at);
};

} // namespace updraft::macos9
