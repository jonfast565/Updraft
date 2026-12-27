#pragma once
#include "updraft/legacy/Proxy.h"

namespace updraft::macos9
{

// The web proxy of the Internet control panel ("Advanced", "Firewalls"), read through Internet Config.
class InternetSettings
{
public:
    static legacy::ProxySettings proxies();
};

} // namespace updraft::macos9
