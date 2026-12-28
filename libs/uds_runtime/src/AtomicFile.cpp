#include "AtomicFile.h"

#include "updraft/base/Fs.h"
#include "updraft/base/Text.h"
#include "updraft/uds/Files.h"

#include <cerrno>
#include <cstring>
#include <filesystem>
#ifdef _WIN32
#include <windows.h>
#include <aclapi.h>
#include <io.h>
#include <sddl.h>
#else
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif
#ifdef __linux__
#include <sys/xattr.h>
#endif
#include <cstddef>

namespace updraft::uds
{

namespace fs = std::filesystem;

std::string AtomicFile::cleanPath(std::string path)
{
#ifdef _WIN32
    for (char& c : path)
    {
        if (c == '\\')
        {
            c = '/';
        }
    }
#endif

    if (path.empty())
    {
        return path;
    }

    const bool abs = path[0] == '/';
    std::vector<std::string> parts;

    for (const std::string& p : base::Text::split(path, '/'))
    {
        if (p.empty() || p == ".")
        {
            continue;
        }

        if (p == ".." && !parts.empty() && parts.back() != "..")
        {
            parts.pop_back();
            continue;
        }

        if (p == ".." && abs && parts.empty())
        {
            continue;
        }

        parts.push_back(p);
    }

    const std::string joined = base::Text::join(parts, "/");

    if (abs)
    {
        return "/" + joined;
    }

    return joined.empty() ? "." : joined;
}

std::string AtomicFile::folderOf(const std::string& path)
{
    const std::size_t slash = path.rfind('/');

    if (slash == std::string::npos)
    {
        return ".";
    }

    return slash == 0 ? "/" : path.substr(0, slash);
}

int AtomicFile::umaskMode()
{
#ifdef _WIN32
    return 0666;
#else
    const mode_t m = ::umask(0);

    ::umask(m);
    return 0666 & ~int(m);
#endif
}

bool AtomicFile::write(std::string_view data)
{
#ifdef _WIN32
    m_out.write(data.data(), std::streamsize(data.size()));
    return bool(m_out);
#else
    for (std::size_t done = 0; done < data.size();)
    {
        const ssize_t n = ::write(m_fd, data.data() + done, data.size() - done);

        if (n < 0 && errno == EINTR)
        {
            continue;
        }

        if (n <= 0)
        {
            m_why = errnoText();
            return false;
        }

        done += std::size_t(n);
    }

    return true;
#endif
}

bool AtomicFile::commit()
{
    if (!m_open)
    {
        return false;
    }

#ifdef _WIN32
    m_out.close();

    bool ok = bool(m_out);
#else
    bool ok = giveRights() && ::fchmod(m_fd, mode_t(m_mode)) == 0 &&
              ::fsync(m_fd) == 0; // the owner first: changing it takes set-id bits away

    if (!ok)
    {
        m_why = errnoText();
    }

    ok = ::close(m_fd) == 0 && ok;
    m_fd = -1;
#endif
    m_open = false;

#ifdef _WIN32
    std::error_code ec;

    if (ok && m_rights && !m_rights->label.empty() && !giveLabel(m_temp, m_rights->label))
    {
        m_why = "its rights can't be set";
        ok = false;
    }

    if (ok && m_rights && m_rights->label.empty() && !takeFoldersRights(m_temp))
    {
        m_why = "its rights can't be set";
        ok = false;
    }

    if (ok)
    {
        fs::rename(base::Fs::path(m_temp), base::Fs::path(m_final), ec);
    }

    if (ok && !ec)
    {
        Files::setMode(m_final, m_mode);
    }

    if (ok && !ec)
    {
        return true;
    }

    if (ec)
    {
        m_why = ec.message();
    }

    fs::remove(base::Fs::path(m_temp), ec);
#else
    if (ok && ::renameat(m_at.folder(), m_temp.c_str(), m_at.folder(), m_at.name()) == 0)
    {
        return true;
    }

    if (ok)
    {
        m_why = errnoText();
    }

    ::unlinkat(m_at.folder(), m_temp.c_str(), 0);
#endif
    return false;
}

void AtomicFile::cancel()
{
    if (!m_open)
    {
        return;
    }

    m_open = false;
#ifdef _WIN32
    m_out.close();

    std::error_code ec;

    fs::remove(base::Fs::path(m_temp), ec);
#else
    ::close(m_fd);
    m_fd = -1;
    ::unlinkat(m_at.folder(), m_temp.c_str(), 0);
#endif
}

std::string AtomicFile::resolve(const std::string& path)
{
    if (!isLink(path))
    {
        return path;
    }

    std::error_code ec;
    const fs::path target = fs::read_symlink(base::Fs::path(path), ec);

    if (ec)
    {
        return path;
    }

    return target.is_absolute() ? base::Fs::utf8(target) : cleanPath(folderOf(path) + "/" + base::Fs::utf8(target));
}

} // namespace updraft::uds
