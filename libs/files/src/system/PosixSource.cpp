#include "PosixSource.h"

#include <cerrno>
#include <cstring>
#include <cstdio>
#include <dirent.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <unistd.h>
#include <cstdint>

namespace updraft::files
{

std::int64_t PosixSource::millis(const struct stat& st)
{
#ifdef __APPLE__
    const auto& t = st.st_mtimespec;
#else
    const auto& t = st.st_mtim;
#endif

    return std::int64_t(t.tv_sec) * 1000 + t.tv_nsec / 1'000'000;
}

} // namespace updraft::files
