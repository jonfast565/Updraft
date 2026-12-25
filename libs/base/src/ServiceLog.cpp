#include "updraft/base/ServiceLog.h"

#ifndef _WIN32
#include <climits>
#include <fcntl.h>
#include <string>
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace updraft::base {

#ifdef _WIN32
void ServiceLog::keepSmall() {}
bool ServiceLog::keepSmall(int, std::size_t, std::size_t) { return false; }
#else
void ServiceLog::keepSmall()
{
    if (::getppid() == 1) keepSmall(STDERR_FILENO, kMost, kKept);   // a file a person redirected to is that person's
}

namespace {
// It is open for writing only; read by its name, if that is still the same file.
int again(int fd, const struct stat &is)
{
#ifdef __APPLE__
    char path[PATH_MAX];
    if (::fcntl(fd, F_GETPATH, path) != 0) return -1;
#else
    const std::string path = "/proc/self/fd/" + std::to_string(fd);
#endif
#ifdef __APPLE__
    const int in = ::open(path, O_RDONLY | O_CLOEXEC | O_NOFOLLOW);
#else
    const int in = ::open(path.c_str(), O_RDONLY | O_CLOEXEC);
#endif
    struct stat other;
    if (in >= 0 && ::fstat(in, &other) == 0 && other.st_ino == is.st_ino && other.st_dev == is.st_dev) return in;
    if (in >= 0) ::close(in);
    return -1;
}
}

bool ServiceLog::keepSmall(int fd, std::size_t most, std::size_t kept)
{
    struct stat is;
    if (::fstat(fd, &is) != 0 || !S_ISREG(is.st_mode) || std::size_t(is.st_size) <= most) return false;
    std::string tail(kept, '\0');
    const int in = again(fd, is);
    const ssize_t n = in < 0 ? 0 : ::pread(in, tail.data(), kept, is.st_size - off_t(kept));
    if (in >= 0) ::close(in);
    tail.resize(n > 0 ? std::size_t(n) : 0);
    tail.erase(0, tail.find('\n') == std::string::npos ? tail.size() : tail.find('\n') + 1);
    const int flags = ::fcntl(fd, F_GETFL);
    if (flags < 0 || ::fcntl(fd, F_SETFL, flags | O_APPEND) != 0 || ::ftruncate(fd, 0) != 0) return false;
    std::size_t done = 0;
    while (done < tail.size()) {
        const ssize_t w = ::write(fd, tail.data() + done, tail.size() - done);
        if (w <= 0) break;
        done += std::size_t(w);
    }
    return true;
}
#endif

} // namespace updraft::base
