#include "updraft/base/Place.h"

#include "updraft/base/Fs.h"
#include "updraft/base/Text.h"

#include <atomic>
#include <cerrno>
#include <cstring>

#ifdef _WIN32
#include "updraft/base/TrustedPath.h"
#include <windows.h>
#else
#include <deque>
#include <dirent.h>
#include <fcntl.h>
#include <unistd.h>
#endif

namespace updraft::base
{

namespace
{

std::atomic<bool> forced{ false };

}

void Place::guardForTests(bool on)
{
    forced = on;
}

#ifdef _WIN32

bool Place::guarded()
{
    if (forced)
    {
        return true;
    }

    static const bool elevated = []
    {
        BYTE sid[SECURITY_MAX_SID_SIZE];
        DWORD n = sizeof sid;
        BOOL member = FALSE;

        return CreateWellKnownSid(WinBuiltinAdministratorsSid, nullptr, sid, &n) &&
               CheckTokenMembership(nullptr, sid, &member) && member;
    }();

    return elevated;
}

std::string Place::refusal(const std::string& path, bool always)
{
    if (!always && !guarded())
    {
        return {};
    }

    const std::string full = Fs::absolutePath(path);
    for (std::size_t at = full.find('/', 3);; at = full.find('/', at + 1))
    {
        const std::string part = full.substr(0, at);
        WIN32_FIND_DATAW d;
        const HANDLE handle = FindFirstFileW(Fs::path(part).make_preferred().c_str(), &d);

        if (handle == INVALID_HANDLE_VALUE)
        {
            return {}; // nothing there, so nothing below it either
        }

        FindClose(handle);

        // junctions and links; a file kept in the cloud is a reparse point too, but leads nowhere else
        const bool leads =
            (d.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) && IsReparseTagNameSurrogate(d.dwReserved0);
        const std::string in = part.substr(0, part.rfind('/') + 1);
        if (leads && !TrustedPath::isTrusted(in, nullptr))
        {
            return part + " is a link in a folder that other people can change";
        }

        if (at == std::string::npos)
        {
            return {};
        }
    }
}

#else

namespace
{

constexpr int kFolder = O_RDONLY | O_DIRECTORY | O_CLOEXEC;

std::string errnoText()
{
    return std::strerror(errno);
}

std::string linkText(int folder, const char* name)
{
    std::string buf(4096, '\0');
    const ssize_t n = ::readlinkat(folder, name, buf.data(), buf.size());

    return n > 0 ? buf.substr(0, std::size_t(n)) : std::string();
}

std::deque<std::string> partsOf(const std::string& path)
{
    std::deque<std::string> parts;

    for (const std::string& p : Text::split(path, '/'))
    {
        if (!p.empty() && p != ".")
        {
            parts.push_back(p);
        }
    }

    return parts;
}

} // namespace

bool Place::guarded()
{
    return forced || ::geteuid() == 0;
}

bool Place::rootOnly(const struct stat& st)
{
    return st.st_uid == 0 && !(st.st_mode & (S_IWGRP | S_IWOTH));
}

int Place::copiedMode(const struct stat& st)
{
    return int(st.st_mode & (guarded() && st.st_uid != 0 ? 0777 : 07777));
}

Place::Place(const std::string& path, Missing folders, LastLink last, Care care)
    : m_folder(AT_FDCWD),
      m_careful(care == Care::Always || guarded()),
      m_name(path),
      m_path(path)
{
    if (m_careful)
    {
        walk(Fs::absolutePath(path), folders, last);
        return;
    }

    if (folders != Missing::Create)
    {
        return;
    }

    const std::size_t slash = path.rfind('/');
    if (slash != std::string::npos && slash > 0 && !Fs::makeDirs(path.substr(0, slash)))
    {
        fail("cannot create directory " + path.substr(0, slash));
    }
}

Place::~Place()
{
    if (m_folder >= 0)
    {
        ::close(m_folder);
    }
}

bool Place::fail(const std::string& why)
{
    m_error = errno;
    m_why = why;
    return false;
}

void Place::enter(int fd)
{
    if (m_folder >= 0)
    {
        ::close(m_folder);
    }

    m_folder = fd;

    struct stat st{};

    m_open = ::fstat(fd, &st) != 0 || !rootOnly(st);
}

// Root's link where nobody else could have put it. In a sticky folder (/tmp) others can't replace what root owns.
bool Place::mayFollow(const struct stat& link) const
{
    struct stat in{};

    if (link.st_uid != 0 || ::fstat(m_folder, &in) != 0 || in.st_uid != 0)
    {
        return false;
    }

    return rootOnly(in) || (in.st_mode & S_ISVTX);
}

bool Place::step(const std::string& part, Missing folders)
{
    int fd = ::openat(m_folder, part.c_str(), kFolder | O_NOFOLLOW);

    if (fd < 0 && errno == ENOENT && folders == Missing::Create)
    {
        if (::mkdirat(m_folder, part.c_str(), 0777) != 0 && errno != EEXIST)
        {
            return fail("cannot create " + part + " for " + m_path + ": " + errnoText());
        }

        fd = ::openat(m_folder, part.c_str(), kFolder | O_NOFOLLOW);
    }

    if (fd < 0)
    {
        return fail(m_path + ": " + part + ": " + errnoText());
    }

    enter(fd);
    return true;
}

bool Place::follow(const std::string& part, const struct stat& link, std::deque<std::string>* parts, int* links)
{
    if (!mayFollow(link))
    {
        errno = ELOOP;
        return fail(m_path + ": " + part +
                    " is a link that somebody other than root can change; refusing to follow it");
    }

    if (++*links > 40)
    {
        errno = ELOOP;
        return fail(m_path + " has too many links");
    }

    const std::string to = linkText(m_folder, part.c_str());

    if (to.empty())
    {
        return fail(m_path + ": cannot read the link " + part);
    }

    const std::deque<std::string> more = partsOf(to);

    parts->insert(parts->begin(), more.begin(), more.end());

    if (to.front() == '/')
    {
        enter(::open("/", kFolder));
    }

    return true;
}

bool Place::walk(const std::string& path, Missing folders, LastLink last)
{
    std::deque<std::string> parts = partsOf(path);

    m_name = parts.empty() ? "." : std::string();

    const int root = ::open("/", kFolder);

    if (root < 0)
    {
        return fail("cannot open /: " + errnoText());
    }

    enter(root);

    int links = 0;
    while (!parts.empty())
    {
        const std::string part = parts.front();

        parts.pop_front();

        struct stat st{};
        const bool there = ::fstatat(m_folder, part.c_str(), &st, AT_SYMLINK_NOFOLLOW) == 0;
        const bool isLink = there && S_ISLNK(st.st_mode) && (!parts.empty() || last == LastLink::Follow);

        if (isLink && !follow(part, st, &parts, &links))
        {
            return false;
        }

        if (isLink)
        {
            continue;
        }

        if (parts.empty() && part != "..")
        {
            m_name = part;
            return true;
        }

        if (!step(part, folders))
        {
            return false;
        }
    }

    m_name = ".";
    return true;
}

bool Place::look(struct stat* st) const
{
    return ok() && ::fstatat(m_folder, name(), st, AT_SYMLINK_NOFOLLOW) == 0;
}

int Place::openRead() const
{
    if (!ok())
    {
        errno = ELOOP;
        return -1;
    }

    return ::openat(m_folder, name(), O_RDONLY | O_CLOEXEC | (m_careful ? O_NOFOLLOW | O_NONBLOCK : 0));
}

int Place::openFolder(const std::string& path)
{
    const Place place(path);

    return place.ok() ? ::openat(place.folder(), place.name(), kFolder | (guarded() ? O_NOFOLLOW : 0)) : -1;
}

bool Place::makeFolder(const std::string& path, std::string* why)
{
    // a name below it, so that it counts as one of the folders on the way
    const Place place(path + "/.x", Missing::Create);

    if (!place.ok() && why)
    {
        *why = place.why();
    }

    return place.ok();
}

std::vector<std::string> Place::list(const std::string& path, bool* ok)
{
    std::vector<std::string> names;
    const int fd = openFolder(path);
    DIR* folder = fd < 0 ? nullptr : ::fdopendir(fd);
    *ok = folder != nullptr;

    if (!folder)
    {
        if (fd >= 0)
        {
            ::close(fd);
        }

        return names;
    }

    while (const dirent* otherDirent = ::readdir(folder))
    {
        if (std::strcmp(otherDirent->d_name, ".") != 0 && std::strcmp(otherDirent->d_name, "..") != 0)
        {
            names.emplace_back(otherDirent->d_name);
        }
    }

    ::closedir(folder);
    return names;
}

#endif

} // namespace updraft::base
