#include "updraft/bundle/OwnFile.h"

#include "updraft/base/Fs.h"
#include "updraft/base/Text.h"
#include "updraft/bundle/BundlePack.h"

#include <algorithm>
#include <filesystem>

#ifdef _WIN32
#include <windows.h>
#else
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace updraft::bundle
{

using base::Fs;
namespace fs = std::filesystem;

bool OwnFile::validPattern(const std::string& p)
{
    if (p.size() > 1024 || !Fs::isAbsolute(p) || base::Text::sanitizeUtf8(p) != p)
    {
        return false;
    }

    const fs::path path = Fs::path(p);

    const std::string name = Fs::utf8(path.filename()), dir = Fs::utf8(path.parent_path());
    if (name.empty() || dir.find_first_of("*?") != std::string::npos)
    {
        return false;
    }

    if (std::any_of(p.begin(), p.end(),
                    [](char c)
                    {
                        return static_cast<unsigned char>(c) < 0x20;
                    }))
    {
        return false;
    }

    return std::none_of(path.begin(), path.end(),
                        [](const fs::path& part)
                        {
                            return part == ".." || part == ".";
                        });
}

bool OwnFile::under(const std::string& dir, const std::string& never)
{
    if (never.empty())
    {
        return false;
    }

    std::error_code ec;
    const fs::path d = fs::weakly_canonical(Fs::path(dir), ec), n = fs::weakly_canonical(Fs::path(never), ec);
    return std::mismatch(n.begin(), n.end(), d.begin(), d.end()).first == n.end();
}

std::vector<std::string> OwnFile::find(const std::string& pattern, const std::string& never)
{
    if (!validPattern(pattern))
    {
        return {};
    }

    const fs::path path = Fs::path(pattern);
    const std::string name = Fs::utf8(path.filename());

    if (under(Fs::utf8(path.parent_path()), never))
    {
        return {};
    }

    std::vector<std::pair<fs::file_time_type, std::string>> found;
    const auto take = [&found](const fs::path& p)
    {
        std::error_code ec;

        if (!fs::is_regular_file(fs::symlink_status(p, ec)))
        {
            return;
        }

        found.emplace_back(fs::last_write_time(p, ec), Fs::utf8(p));
    };

    if (name.find_first_of("*?") == std::string::npos)
    {
        take(path);
    }
    else
    {
        std::error_code ec;
        for (fs::directory_iterator it(path.parent_path(), ec), end; !ec && it != end; it.increment(ec))
        {
            if (BundlePack::matches(name, Fs::utf8(it->path().filename())))
            {
                take(it->path());
            }
        }
    }

    std::sort(found.begin(), found.end(),
              [](const auto& a, const auto& b)
              {
                  return a.first != b.first ? a.first > b.first : a.second < b.second;
              });
    std::vector<std::string> out;

    for (auto& f : found)
    {
        out.push_back(std::move(f.second));
    }

    return out;
}

#ifdef _WIN32
OwnFile::Tail OwnFile::tail(const std::string& path, std::int64_t max)
{
    Tail t;
    // shared with whoever is writing the log; the reparse point itself is opened, not what it points at
    const HANDLE h =
        CreateFileW(Fs::path(path).c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                    nullptr, OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT, nullptr);

    if (h == INVALID_HANDLE_VALUE)
    {
        return t;
    }

    BY_HANDLE_FILE_INFORMATION i{};
    const bool plain = GetFileType(h) == FILE_TYPE_DISK && GetFileInformationByHandle(h, &i) && i.nNumberOfLinks == 1 &&
                       !(i.dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT));
    if (plain)
    {
        t.size = (std::int64_t(i.nFileSizeHigh) << 32) | i.nFileSizeLow;
        LARGE_INTEGER at;
        at.QuadPart = std::max<std::int64_t>(0, t.size - max);
        t.ok = SetFilePointerEx(h, at, nullptr, FILE_BEGIN);
        t.data.resize(std::size_t(std::min(t.size, max)));
        std::size_t done = 0;

        for (DWORD n = 0; t.ok && done < t.data.size(); done += n)
        {
            t.ok = ReadFile(h, t.data.data() + done, DWORD(t.data.size() - done), &n, nullptr);

            if (n == 0)
            {
                break;
            }
        }

        t.data.resize(done);
    }

    CloseHandle(h);
    return t;
}
#else
OwnFile::Tail OwnFile::tail(const std::string& path, std::int64_t max)
{
    Tail t;
    const int fd = ::open(path.c_str(), O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC); // a pipe must not hold us up

    if (fd < 0)
    {
        return t;
    }

    struct stat st{};
    if (::fstat(fd, &st) == 0 && S_ISREG(st.st_mode) && st.st_nlink == 1)
    {
        t.size = st.st_size;
        const std::int64_t from = std::max<std::int64_t>(0, t.size - max);
        t.data.resize(std::size_t(t.size - from));
        std::size_t done = 0;
        ssize_t n = 1;

        while (done < t.data.size() &&
               (n = ::pread(fd, t.data.data() + done, t.data.size() - done, off_t(from) + off_t(done))) > 0)
        {
            done += std::size_t(n);
        }

        t.data.resize(done); // it may have been cut short while it was read
        t.ok = n >= 0;
    }

    ::close(fd);
    return t;
}
#endif

} // namespace updraft::bundle
