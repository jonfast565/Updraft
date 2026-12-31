#include "PathTrust.h"
#ifdef _WIN32
#include "WindowsTrust.h"
#else
#include "PosixTrust.h"
#endif
#include "updraft/base/Fs.h"

#include <system_error>
#include <utility>

namespace updraft::base
{

const PathTrust& PathTrust::here()
{
#ifdef _WIN32
    static const WindowsTrust trust;
#else
    static const PosixTrust trust;
#endif

    return trust;
}

bool PathTrust::fail(std::string* why, std::string m)
{
    if (why)
    {
        *why = std::move(m);
    }

    return false;
}

bool PathTrust::createDirs(const std::string& dir)
{
    std::error_code ec;

    if (std::filesystem::exists(native(dir), ec))
    {
        return true;
    }

    std::filesystem::create_directories(native(dir), ec);
    return !ec;
}

std::filesystem::path PathTrust::native(const std::string& utf8)
{
    return Fs::path(utf8);
}

} // namespace updraft::base
