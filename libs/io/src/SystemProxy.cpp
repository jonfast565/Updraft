#include "updraft/io/SystemProxy.h"
#if defined(_WIN32)
#include "system/WindowsProxy.h"
#elif defined(__APPLE__)
#include "updraft/io/MacProxy.h"
#else
#include "updraft/io/ProxyRules.h"
#endif

namespace updraft::io
{

ProxyChoice SystemProxy::forUrl(const std::string& url)
{
#if defined(_WIN32)
    return WindowsProxy::forUrl(url);
#elif defined(__APPLE__)
    return MacProxy::forUrl(url);
#else
    return ProxyRules::isLocal(ProxyRules::hostOf(url)) ? ProxyChoice::direct() : ProxyChoice::environment();
#endif
}

} // namespace updraft::io
