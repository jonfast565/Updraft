#include "SystemTrust.h"
#if defined(_WIN32)
#include "system/WindowsTrust.h"
#elif defined(__APPLE__)
#include "system/MacTrust.h"
#else
#include "system/FileTrust.h"
#endif

namespace updraft::ws
{

bool SystemTrust::apply(boost::asio::ssl::context& ctx, const std::string& host)
{
#if defined(_WIN32)
    return WindowsTrust::apply(ctx, host);
#elif defined(__APPLE__)
    return MacTrust::apply(ctx, host);
#else
    return FileTrust::apply(ctx, host);
#endif
}

} // namespace updraft::ws
