#include "VersionSource.h"
#if defined(_WIN32)
#include "WindowsVersion.h"
#elif defined(__APPLE__)
#include "MacVersion.h"
#else
#include "UnixVersion.h"
#endif

namespace updraft::uds
{

const VersionSource& VersionSource::here()
{
#if defined(_WIN32)
    static const WindowsVersion source;
#elif defined(__APPLE__)
    static const MacVersion source;
#else
    static const UnixVersion source;
#endif

    return source;
}

} // namespace updraft::uds
