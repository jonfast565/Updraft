#include "PosixCalls.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Platform.h"
#include "updraft/base/Text.h"

#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <pwd.h>
#include <sys/utsname.h>
#include <unistd.h>

namespace updraft::base
{

Arch PosixCalls::arch() const
{
    utsname u{};

    if (::uname(&u) != 0)
    {
        return Arch::Unknown;
    }

    const std::string machine = u.machine;

    if (machine == "x86_64" || machine == "amd64")
    {
        return Arch::X64;
    }

    if (machine == "arm64" || machine == "aarch64")
    {
        return Arch::Arm64;
    }

    if (machine == "i386" || machine == "i486" || machine == "i586" || machine == "i686")
    {
        return Arch::X86;
    }

    return Arch::Unknown;
}

std::string PosixCalls::hostName() const
{
    char buf[256] = {};

    if (::gethostname(buf, sizeof buf - 1) != 0)
    {
        return {};
    }

    return buf;
}

std::string PosixCalls::homeDir() const
{
    std::string home;

    return variable("HOME", &home) && !home.empty() ? Platform::withoutTrailingSlash(home) : noHome();
}

std::string PosixCalls::tempDir() const
{
    std::string dir;

    if (!variable("TMPDIR", &dir) || dir.empty())
    {
        dir = ownTemp();
    }

    if (dir.empty())
    {
        return "/tmp";
    }

    if (dir[0] != '/')
    {
        std::error_code ec;

        dir = Fs::utf8(std::filesystem::absolute(Fs::path(dir), ec));
    }

    return Platform::withoutTrailingSlash(dir);
}

std::string PosixCalls::accountHome() const
{
    const passwd* account = ::getpwuid(::getuid());

    return account && account->pw_dir ? account->pw_dir : "";
}

std::int64_t PosixCalls::userId() const
{
    return std::int64_t(::getuid());
}

bool PosixCalls::variable(const std::string& name, std::string* value) const
{
    const char* v = std::getenv(name.c_str());

    if (!v)
    {
        return false;
    }

    *value = v;

    return true;
}

std::string PosixCalls::kernelVersion() const
{
    struct utsname u{};

    return ::uname(&u) == 0 ? std::string(u.release) : std::string();
}

SystemStats::Space PosixCalls::disk(const std::string& dir) const
{
    SystemStats::Space space;
    std::error_code ec;
    const std::filesystem::space_info info = std::filesystem::space(Fs::existingParent(dir), ec);

    if (ec || info.capacity == 0)
    {
        return space;
    }

    space.totalBytes = std::int64_t(info.capacity);
    space.usedBytes = std::int64_t(info.capacity - std::min(info.free, info.capacity));
    return space;
}

} // namespace updraft::base
