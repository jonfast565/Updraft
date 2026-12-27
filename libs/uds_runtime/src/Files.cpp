#include "updraft/uds/Files.h"
#include "Place.h"

#include "updraft/base/Crypto.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Text.h"
#include "updraft/base/TrustedPath.h"

#include <cerrno>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <random>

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

namespace updraft::uds
{

namespace fs = std::filesystem;
using base::Fs;

namespace
{

bool fail(std::string* err, const std::string& why)
{
    if (err)
    {
        *err = why;
    }

    return false;
}

std::string errnoText()
{
    return std::strerror(errno);
}
#ifdef __linux__
constexpr const char* kLabel = "security.selinux";
#endif

fs::file_status linkStatus(const std::string& p)
{
    std::error_code ec;
    return fs::symlink_status(Fs::path(p), ec);
}

fs::file_status targetStatus(const std::string& p)
{
    std::error_code ec;
    return fs::status(Fs::path(p), ec);
}

bool isLink(const std::string& p)
{
    return fs::is_symlink(linkStatus(p));
}

bool isDir(const std::string& p)
{
    return fs::is_directory(targetStatus(p));
}

bool exists(const std::string& p)
{
    return fs::exists(targetStatus(p));
} // follows links: a dangling one is missing

// QDir::cleanPath: '/' separated, no empty or "." parts, ".." folded where it can be, no trailing '/'.
std::string cleanPath(std::string path)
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

// QFileInfo::path(): the folder part, "." when there is none.
std::string folderOf(const std::string& path)
{
    const std::size_t slash = path.rfind('/');

    if (slash == std::string::npos)
    {
        return ".";
    }

    return slash == 0 ? "/" : path.substr(0, slash);
}

std::string absoluteFolderOf(const std::string& path)
{
    std::error_code ec;
    const fs::path p = Fs::path(path);
    const std::string abs = p.is_absolute() ? path : Fs::utf8(fs::current_path(ec) / p);
    return folderOf(cleanPath(abs));
}

std::string canonical(const std::string& p)
{
    std::error_code ec;
    const fs::path c = fs::canonical(Fs::path(p), ec);
    return ec ? std::string() : Fs::utf8(c.generic_u8string()); // '/' on Windows too, as Fs::cleanPath writes it
}

int umaskMode()
{
#ifdef _WIN32
    return 0666;
#else
    const mode_t m = ::umask(0);
    ::umask(m);
    return 0666 & ~int(m);
#endif
}

// What QSaveFile did: write a sibling temp file, then rename it over the final name. A symlink at the name is written
// through to its target; an existing file's permissions are kept.
class AtomicFile
{
public:
    enum class Link
    {
        WriteThrough,
        Replace
    };
    explicit AtomicFile(const std::string& path, Link link = Link::WriteThrough,
                        [[maybe_unused]] bool shut = false) // shut: nobody else can open it before it is whole
        : m_final(Place::guarded() || link == Link::Replace ? path : resolve(path))
#ifndef _WIN32
          ,
          m_at(m_final, Place::Missing::Fail, link == Link::Replace ? Place::LastLink::Keep : Place::LastLink::Follow)
#endif
    {
        const std::string suffix = ".tmp-" + std::to_string(std::random_device()());
#ifdef _WIN32
        m_temp = m_final + suffix;
        const int mode = Files::modeOf(m_final);
        m_mode = mode >= 0 ? mode : umaskMode();

        if (m_why = Place::refusal(m_final); !m_why.empty())
        {
            return;
        }

        if (shut && !makeShut(m_temp))
        {
            m_why = "it can't be made";
            return;
        }

        m_out.open(Fs::path(m_temp), std::ios::binary | std::ios::trunc);
        m_open = bool(m_out);
#else
        if (!m_at.ok())
        {
            m_why = m_at.why();
            return;
        }

        m_temp = m_at.name() + suffix;
        struct stat st{};
        m_there = ::fstatat(m_at.folder(), m_at.name(), &st, 0) == 0;
        m_mode = m_there ? Place::copiedMode(st) : umaskMode();
        m_fd = ::openat(m_at.folder(), m_temp.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0600);
        m_open = m_fd >= 0;

        if (!m_open)
        {
            m_why = errnoText();
        }
#endif
    }

    ~AtomicFile() { cancel(); }

    AtomicFile(const AtomicFile&) = delete;
    AtomicFile& operator=(const AtomicFile&) = delete;

    bool isOpen() const { return m_open; }

    // QSaveFile's rule: an existing file this process may not write is not replaced behind its back.
    bool replacesReadOnly() const
    {
#ifdef _WIN32
        return exists(m_final) && (targetStatus(m_final).permissions() & fs::perms::owner_write) == fs::perms::none;
#else
        return m_there && ::faccessat(m_at.folder(), m_at.name(), W_OK, 0) != 0;
#endif
    }

    const std::string& finalPath() const { return m_final; }

    const std::string& why() const { return m_why; }

    void setMode(int mode) { m_mode = mode; }

    void setRights(const Files::Rights& r)
    {
        m_mode = r.mode >= 0 ? r.mode : 0644;
        m_rights = &r;
    } // which has to outlive this

    bool write(std::string_view data)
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

    bool commit()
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
            fs::rename(Fs::path(m_temp), Fs::path(m_final), ec);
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

        fs::remove(Fs::path(m_temp), ec);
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

    void cancel()
    {
        if (!m_open)
        {
            return;
        }

        m_open = false;
#ifdef _WIN32
        m_out.close();
        std::error_code ec;
        fs::remove(Fs::path(m_temp), ec);
#else
        ::close(m_fd);
        m_fd = -1;
        ::unlinkat(m_at.folder(), m_temp.c_str(), 0);
#endif
    }

private:
    static std::string resolve(const std::string& path)
    {
        if (!isLink(path))
        {
            return path;
        }

        std::error_code ec;
        const fs::path target = fs::read_symlink(Fs::path(path), ec);

        if (ec)
        {
            return path;
        }

        return target.is_absolute() ? Fs::utf8(target) : cleanPath(folderOf(path) + "/" + Fs::utf8(target));
    }

#ifdef _WIN32
    static bool makeShut(const std::string& file)
    {
        SECURITY_ATTRIBUTES who{ sizeof who, nullptr, FALSE };

        if (!ConvertStringSecurityDescriptorToSecurityDescriptorW(L"D:P(A;;FA;;;SY)(A;;FA;;;BA)(A;;FA;;;OW)",
                                                                  SDDL_REVISION_1, &who.lpSecurityDescriptor, nullptr))
        {
            return false;
        }

        const HANDLE h =
            CreateFileW(Fs::path(file).c_str(), GENERIC_WRITE, 0, &who, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
        LocalFree(who.lpSecurityDescriptor);

        if (h == INVALID_HANDLE_VALUE)
        {
            return false;
        }

        CloseHandle(h);
        return true;
    }

    // Those a new file gets there: an empty list of its own, and what its folder hands down.
    static bool takeFoldersRights(const std::string& file)
    {
        ACL none{};
        std::wstring name = Fs::path(file).wstring();
        return InitializeAcl(&none, sizeof none, ACL_REVISION) &&
               SetNamedSecurityInfoW(name.data(), SE_FILE_OBJECT,
                                     DACL_SECURITY_INFORMATION | UNPROTECTED_DACL_SECURITY_INFORMATION, nullptr,
                                     nullptr, &none, nullptr) == ERROR_SUCCESS;
    }

    static bool giveLabel(const std::string& file, const std::string& sddl)
    {
        PSECURITY_DESCRIPTOR sd = nullptr;

        if (!ConvertStringSecurityDescriptorToSecurityDescriptorW(Fs::path(sddl).c_str(), SDDL_REVISION_1, &sd,
                                                                  nullptr))
        {
            return false;
        }

        const std::wstring name = Fs::path(file).wstring();
        // Another owner than oneself takes a privilege: without it the access list alone has to do.
        const bool ok = SetFileSecurityW(name.c_str(), OWNER_SECURITY_INFORMATION | DACL_SECURITY_INFORMATION, sd) ||
                        SetFileSecurityW(name.c_str(), DACL_SECURITY_INFORMATION, sd);
        LocalFree(sd);
        return ok;
    }
#else
    bool giveRights()
    {
        if (!m_rights)
        {
            return true;
        }

        if ((m_rights->owner >= 0 || m_rights->group >= 0) &&
            ::fchown(m_fd, uid_t(m_rights->owner), gid_t(m_rights->group)) != 0)
        {
            return false;
        }

#ifdef __linux__
        if (!m_rights->label.empty() &&
            ::fsetxattr(m_fd, kLabel, m_rights->label.data(), m_rights->label.size(), 0) != 0 && errno != ENOTSUP)
        {
            return false;
        }
#endif

        return true;
    }
#endif

    const Files::Rights* m_rights = nullptr;
    std::string m_final;
#ifndef _WIN32
    Place m_at;
    bool m_there = false;
#endif
    std::string m_temp, m_why;
    int m_mode = 0644;
    bool m_open = false;
#ifdef _WIN32
    std::ofstream m_out;
#else
    int m_fd = -1;
#endif
};

} // namespace

// A file read from start to end. A reader in an administrator's process takes no link somebody else can change.
class Files::Source
{
public:
#ifdef _WIN32
    explicit Source(const std::string& path)
        : m_in(Fs::path(path), std::ios::binary)
    {
        m_why = m_in ? std::string() : errnoText();
    }

    std::ptrdiff_t read(char* to, std::size_t size)
    {
        m_in.read(to, std::streamsize(size));
        return m_in.bad() ? -1 : std::ptrdiff_t(m_in.gcount());
    }
#else
    explicit Source(const std::string& path)
        : m_at(path, Place::Missing::Fail, Place::LastLink::Follow),
          m_fd(m_at.openRead())
    {
        if (m_fd < 0)
        {
            m_why = m_at.ok() ? errnoText() : m_at.why();
        }
        else if (::fstat(m_fd, &m_stat) != 0)
        {
            m_why = errnoText();
        }
    }

    ~Source()
    {
        if (m_fd >= 0)
        {
            ::close(m_fd);
        }
    }

    Source(const Source&) = delete;
    Source& operator=(const Source&) = delete;

    std::ptrdiff_t read(char* to, std::size_t size)
    {
        ssize_t n = 0;

        do
        {
            n = ::read(m_fd, to, size);
        } while (n < 0 && errno == EINTR);

        return n;
    }

    const struct stat& status() const { return m_stat; }

    // Only root can have made it what it is: the file and its folder are root's and nobody else may write them.
    bool rootOnly() const { return !m_at.othersCanWrite() && Place::rootOnly(m_stat); }
#endif
    const std::string& why() const { return m_why; } // "" when it is open

private:
    std::string m_why;
#ifdef _WIN32
    std::ifstream m_in;
#else
    Place m_at;
    int m_fd = -1;
    struct stat m_stat{};
#endif
};

int Files::modeOf(const std::string& path)
{
    const fs::file_status s = targetStatus(path);
    return fs::exists(s) ? int(s.permissions() & fs::perms::all) : -1;
}

bool Files::setMode(const std::string& path, int mode)
{
#ifdef _WIN32
    if (!Place::refusal(path).empty())
    {
        return false;
    }

    std::error_code ec;
    fs::permissions(Fs::path(path), fs::perms(mode) & fs::perms::all, fs::perm_options::replace, ec);
    return !ec;
#else
    if (!Place::guarded())
    {
        return ::chmod(path.c_str(), mode_t(mode & 07777)) == 0;
    }

    const Place at(path, Place::Missing::Fail, Place::LastLink::Follow);
    const int fd = at.openRead();

    if (fd < 0)
    {
        return false;
    }

    // A second name of a file elsewhere (/etc/shadow) can be planted without being a link: leave such a file alone.
    struct stat st{};
    const bool planted = ::fstat(fd, &st) != 0 || (S_ISREG(st.st_mode) && st.st_nlink > 1 && at.othersCanWrite());
    const bool ok = !planted && ::fchmod(fd, mode_t(mode & 07777)) == 0;
    ::close(fd);
    return ok;
#endif
}

bool Files::isInside(const std::string& child, const std::string& root)
{
    const std::string c = canonical(child), r = canonical(root);
    return !c.empty() && !r.empty() && c.rfind(r + "/", 0) == 0;
}

bool Files::existsAny(const std::string& path)
{
    return Fs::existsAny(path);
}

bool Files::isLink(const std::string& path)
{
    return uds::isLink(path);
}

bool Files::isDir(const std::string& path)
{
    return uds::isDir(path);
}

bool Files::exists(const std::string& path)
{
    return uds::exists(path);
}

bool Files::isFile(const std::string& path)
{
    return fs::is_regular_file(targetStatus(path));
}

std::string Files::folderOf(const std::string& path)
{
    return uds::folderOf(path);
}

std::string Files::fileName(const std::string& path)
{
    return path.substr(path.rfind('/') + 1);
}

std::vector<std::string> Files::missingDirs(const std::string& dir)
{
    std::vector<std::string> chain;

    std::string cur = cleanPath(dir);
    while (!cur.empty() && !exists(cur))
    {
        chain.insert(chain.begin(), cur);
        const std::string parent = folderOf(cur);

        if (parent == cur)
        {
            break;
        }

        cur = parent;
    }

    return chain;
}

bool Files::ensureParent(const std::string& path, std::string* err)
{
    const std::string parent = absoluteFolderOf(path);

    if (isDir(parent))
    {
        return true;
    }

    if (makePath(parent) && isDir(parent))
    {
        return true;
    }

    return fail(err, "cannot create directory " + parent);
}

bool Files::makePath(const std::string& dir)
{
#ifdef _WIN32
    if (!Place::refusal(dir).empty())
    {
        return false;
    }

    std::error_code ec;
    fs::create_directories(Fs::path(dir), ec);
    return !ec;
#else
    return Place::makeFolder(dir, nullptr);
#endif
}

bool Files::removeEmptyDir(const std::string& dir)
{
#ifdef _WIN32
    std::error_code ec;
    return Place::refusal(dir).empty() && fs::remove(Fs::path(dir), ec) && !ec;
#else
    const Place at(dir);
    return at.ok() && ::unlinkat(at.folder(), at.name(), AT_REMOVEDIR) == 0;
#endif
}

bool Files::rename(const std::string& from, const std::string& to)
{
    if (exists(to))
    {
        return false;
    }

    return renameOver(from, to, nullptr);
}

bool Files::renameOver(const std::string& from, const std::string& to, std::string* err)
{
#ifdef _WIN32
    if (const std::string why = Place::refusal(from) + Place::refusal(to); !why.empty())
    {
        return fail(err, why);
    }

    std::error_code ec;
    fs::rename(Fs::path(from), Fs::path(to), ec);
    return !ec || fail(err, ec.message());
#else
    const Place a(from), b(to);

    if (!a.ok() || !b.ok())
    {
        return fail(err, a.ok() ? b.why() : a.why());
    }

    return ::renameat(a.folder(), a.name(), b.folder(), b.name()) == 0 || fail(err, errnoText());
#endif
}

bool Files::removeFileOrLink(const std::string& path)
{
#ifdef _WIN32
    if (!Place::refusal(path).empty() || (!isLink(path) && !isFile(path)))
    {
        return false;
    }

    std::error_code ec;
    return fs::remove(Fs::path(path), ec) && !ec;
#else
    const Place at(path);

    struct stat st{};
    if (!at.look(&st) || !(S_ISLNK(st.st_mode) || S_ISREG(st.st_mode)))
    {
        return false;
    }

    return ::unlinkat(at.folder(), at.name(), 0) == 0;
#endif
}

bool Files::copyFile(const std::string& from, const std::string& to, std::string* err)
{
    return copy(from, to, false, err);
}

bool Files::copyRootOwned(const std::string& from, const std::string& to, std::string* err)
{
    return copy(from, to, true, err);
}

#ifdef _WIN32
bool Files::copy(const std::string& from, const std::string& to, bool rootOwned, std::string* err)
{
    if (const std::string why = Place::refusal(from) + Place::refusal(to); !why.empty())
    {
        return fail(err, why);
    }

    if (const std::string doubt = rootOwned ? doubtAbout(Source(from), from) : std::string(); !doubt.empty())
    {
        return fail(err, doubt);
    }

    if (!ensureParent(to, err))
    {
        return false;
    }

    std::error_code ec;

    if (existsAny(to))
    {
        fs::remove(Fs::path(to), ec);
    }

    fs::copy_file(Fs::path(from), Fs::path(to), fs::copy_options::overwrite_existing, ec);

    if (ec)
    {
        return fail(err, "cannot copy " + from + " to " + to + ": " + ec.message());
    }

    setMode(to, modeOf(from));
    return true;
}
#else
bool Files::copy(const std::string& from, const std::string& to, bool rootOwned, std::string* err)
{
    const auto failed = [&](const std::string& why)
    {
        return fail(err, "cannot copy " + from + " to " + to + ": " + why);
    };

    Source in(from);

    if (!in.why().empty())
    {
        return failed(in.why());
    }

    if (const std::string doubt = rootOwned ? doubtAbout(in, from) : std::string(); !doubt.empty())
    {
        return failed(doubt);
    }

    if (!S_ISREG(in.status().st_mode))
    {
        return failed("not a file");
    }

    if (!ensureParent(to, err))
    {
        return false;
    }

    AtomicFile out(to, AtomicFile::Link::Replace);

    if (!out.isOpen())
    {
        return failed(out.why());
    }

    std::string buf(std::size_t(1) << 20, '\0');
    std::ptrdiff_t n = 0;

    while ((n = in.read(buf.data(), buf.size())) > 0)
    {
        if (!out.write(std::string_view(buf.data(), std::size_t(n))))
        {
            return failed(out.why());
        }
    }

    if (n < 0)
    {
        return failed("it can't be read");
    }

    out.setMode(Place::copiedMode(in.status()));
    return out.commit() || failed(out.why());
}
#endif

bool Files::syncFile(const std::string& path, std::string* err)
{
#ifdef _WIN32
    // untested: lives behind the Windows build
    const HANDLE h = CreateFileW(Fs::path(path).c_str(), GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr,
                                 OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);

    if (h == INVALID_HANDLE_VALUE)
    {
        return fail(err, "cannot open " + path + " to sync it");
    }

    const bool ok = FlushFileBuffers(h) != 0;
    CloseHandle(h);
    return ok || fail(err, "cannot sync " + path);
#else
    const auto syncFd = [](const std::string& p, bool full)
    {
        const int fd = ::open(p.c_str(), O_RDONLY | O_CLOEXEC);

        if (fd < 0)
        {
            return false;
        }

#ifdef __APPLE__
        // plain fsync() on macOS does not reach the platter/NAND; F_FULLFSYNC does
        const bool ok = full ? ::fcntl(fd, F_FULLFSYNC) == 0 || ::fsync(fd) == 0 : ::fsync(fd) == 0;
#else
        (void)full;
        const bool ok = ::fsync(fd) == 0;
#endif
        ::close(fd);
        return ok;
    };

    if (!syncFd(path, true))
    {
        return fail(err, "cannot sync " + path);
    }

    syncFd(absoluteFolderOf(path), false); // best effort: make the directory entry durable too
    return true;
#endif
}

bool Files::copyFileDurable(const std::string& from, const std::string& to, std::string* err)
{
    return copyFile(from, to, err) && syncFile(to, err);
}

std::vector<std::string> Files::list(const std::string& dir, bool* ok)
{
#ifdef _WIN32
    std::vector<std::string> names;
    std::error_code ec;

    for (fs::directory_iterator it(Fs::path(dir), ec), end; !ec && it != end; it.increment(ec))
    {
        names.push_back(Fs::utf8(it->path().filename()));
    }

    *ok = !ec;
    return names;
#else
    return Place::list(dir, ok);
#endif
}

bool Files::copyTree(const std::string& from, const std::string& to, std::string* err)
{
    // a link stays a link: its target may be anything, also what only root may read
    if (isLink(from))
    {
        const std::string target = readLink(from); // before anything goes: `to` may be the same link

        if (target.empty())
        {
            return fail(err, "cannot read the link " + from);
        }

        return ensureParent(to, err) && (!existsAny(to) || removeTree(to, err)) && makeSymlink(target, to, err);
    }

    if (fs::is_regular_file(targetStatus(from)))
    {
        return copyFile(from, to, err);
    }

    if (!isDir(from))
    {
        return fail(err, "cannot copy " + from + ": no such file or directory");
    }

    if (!makePath(to) || !isDir(to))
    {
        return fail(err, "cannot create " + to);
    }

    bool ok = false;

    for (const std::string& name : list(from, &ok))
    {
        if (!copyTree(from + "/" + name, to + "/" + name, err))
        {
            return false;
        }
    }

    if (!ok)
    {
        return fail(err, "cannot read " + from);
    }

    setMode(to, modeOf(from) & (Place::guarded() ? 0777 : 07777));
    return true;
}

bool Files::removeTree(const std::string& path, std::string* err)
{
    if (isLink(path) || fs::is_regular_file(targetStatus(path)))
    {
        return removeFileOrLink(path) || fail(err, "cannot remove " + path);
    }

    if (!exists(path))
    {
        return true;
    }

    // Make sure read-only directories can be emptied (restored from backup with their old mode afterwards).
    setMode(path, modeOf(path) | 0700);

#ifdef _WIN32
    if (const std::string why = Place::refusal(path); !why.empty())
    {
        return fail(err, why);
    }

    std::error_code ec;
    fs::remove_all(Fs::path(path), ec);
#else
    emptyAndRemove(path);
#endif

    if (existsAny(path))
    {
        return fail(err, "cannot remove directory " + path);
    }

    return true;
}

#ifndef _WIN32
// Whatever is at `path`, a link never followed. Goes on after a failure: what is left shows at the end.
void Files::emptyAndRemove(const std::string& path)
{
    const Place at(path);
    struct stat st{};

    if (!at.look(&st))
    {
        return;
    }

    if (!S_ISDIR(st.st_mode))
    {
        ::unlinkat(at.folder(), at.name(), 0);
        return;
    }

    if ((st.st_mode & 0700) != 0700)
    {
        setMode(path, int(st.st_mode & 07777) | 0700);
    }

    bool ok = false;
    for (const std::string& name : Place::list(path, &ok))
    {
        emptyAndRemove(path + "/" + name);
    }

    ::unlinkat(at.folder(), at.name(), AT_REMOVEDIR);
}
#endif

bool Files::moveTree(const std::string& from, const std::string& to, std::string* err)
{
    if (!existsAny(from))
    {
        return fail(err, "cannot move " + from + ": no such file or directory");
    }

    if (Fs::absolutePath(from) == Fs::absolutePath(to))
    {
        return true; // it is there already; below, the source would go
    }

    if (!ensureParent(to, err))
    {
        return false;
    }

    if (!existsAny(to) && renameOver(from, to, nullptr))
    {
        return true; // a rename never replaces what is there; that goes through the copy below
    }

    // Different volumes (backup dir vs. install dir): copy, then remove the source.
    if (!copyTree(from, to, err))
    {
        return false;
    }

    return removeTree(from, err);
}

bool Files::installFile(const std::string& src, const std::string& dest, const std::string& expectedSha256, int mode,
                        std::string* err, const std::function<void(std::int64_t)>& onChunk)
{
    if (isDir(src))
    {
        return fail(err, "cannot read " + src + ": file to open is a directory");
    }

    Source in(src);

    if (!in.why().empty())
    {
        return fail(err, "cannot read " + src + ": " + in.why());
    }

    if (!ensureParent(dest, err))
    {
        return false;
    }

    AtomicFile out(dest);

    if (out.replacesReadOnly())
    {
        return fail(err, "cannot write " + dest + ": Existing file " + out.finalPath() + " is not writable");
    }

    if (!out.isOpen())
    {
        return fail(err, "cannot write " + dest + ": " + out.why());
    }

    base::Sha256 h;
    std::string buf(std::size_t(1) << 20, '\0');
    std::ptrdiff_t n = 0;

    while ((n = in.read(buf.data(), buf.size())) > 0)
    {
        const std::string_view chunk(buf.data(), std::size_t(n));
        h.add(chunk);

        if (!out.write(chunk))
        {
            return fail(err, "write failed for " + dest + ": " + out.why());
        }

        if (onChunk)
        {
            onChunk(n);
        }
    }

    if (n < 0)
    {
        return fail(err, "read failed for " + src);
    }

    if (!expectedSha256.empty() && base::Crypto::toHex(h.finish()) != expectedSha256)
    {
        return fail(err, "payload file " + src + " does not match its recorded checksum");
    }

    out.setMode(mode >= 0 ? mode : (std::max(modeOf(src), 0) | 0200));

    if (!out.commit())
    {
        return fail(err, "cannot finalize " + dest + ": " + out.why());
    }

    return true;
}

bool Files::onlyParkedFiles(const std::string& dir)
{
#ifdef _WIN32
    std::error_code ec;

    for (std::filesystem::recursive_directory_iterator it(Fs::path(dir), ec), end; !ec && it != end; it.increment(ec))
    {
        if (!it->is_directory(ec) && Fs::utf8(it->path().filename()).find(".updraft-old-") == std::string::npos)
        {
            return false;
        }
    }

    return !ec;
#else
    (void)dir;
    return false;
#endif
}

bool Files::deleteAtReboot(const std::string& path)
{
#ifdef _WIN32
    return MoveFileExW(Fs::path(path).make_preferred().c_str(), nullptr, MOVEFILE_DELAY_UNTIL_REBOOT) != 0;
#else
    (void)path;
    return false;
#endif
}

std::string Files::readLink(const std::string& path)
{
#ifdef _WIN32
    std::error_code ec;
    const fs::path t = fs::read_symlink(Fs::path(path), ec);
    return ec ? std::string() : Fs::utf8(t);
#else
    std::string buf(4096, '\0');
    const ssize_t n = ::readlink(path.c_str(), buf.data(), buf.size());
    return n > 0 ? buf.substr(0, std::size_t(n)) : std::string();
#endif
}

bool Files::makeSymlink(const std::string& target, const std::string& linkPath, std::string* err)
{
#ifdef _WIN32
    (void)target;
    (void)linkPath;
    return fail(err, "symlinks are not supported on this platform");
#else
    const Place at(linkPath);
    if (at.ok() && ::symlinkat(target.c_str(), at.folder(), at.name()) == 0)
    {
        return true;
    }

    return fail(err, "cannot create symlink " + linkPath + " -> " + target);
#endif
}

bool Files::writeFile(const std::string& path, std::string_view data, int keepMode, std::string* err)
{
    if (!ensureParent(path, err))
    {
        return false;
    }

    AtomicFile f(path);

    if (f.replacesReadOnly())
    {
        return fail(err, "cannot write " + path + ": Existing file " + f.finalPath() + " is not writable");
    }

    if (!f.isOpen())
    {
        return fail(err, "cannot write " + path + ": " + f.why());
    }

    if (keepMode >= 0)
    {
        f.setMode(keepMode);
    }

    if (!f.write(data) || !f.commit())
    {
        return fail(err, "cannot write " + path + ": " + f.why());
    }

    return true;
}

bool Files::replaceFile(const std::string& path, std::string_view data, const Rights& rights, std::string* err)
{
    if (isLink(path))
    {
        return fail(err, path + " is a link");
    }

    AtomicFile f(path, AtomicFile::Link::WriteThrough, true);

    if (f.replacesReadOnly())
    {
        return fail(err, "cannot write " + path + ": it is read-only");
    }

    if (!f.isOpen())
    {
        return fail(err, "cannot write " + path + ": " + f.why());
    }

    f.setRights(rights);

    if (!f.write(data) || !f.commit())
    {
        return fail(err, "cannot write " + path + ": " + f.why());
    }

    return true;
}

#ifdef _WIN32
bool Files::rightsOf(const std::string& path, Rights* out, std::string* err)
{
    constexpr SECURITY_INFORMATION kWhat = OWNER_SECURITY_INFORMATION | DACL_SECURITY_INFORMATION;
    PSECURITY_DESCRIPTOR sd = nullptr;
    LPWSTR text = nullptr;
    std::wstring name = Fs::path(path).wstring();
    const bool read = GetNamedSecurityInfoW(name.data(), SE_FILE_OBJECT, kWhat, nullptr, nullptr, nullptr, nullptr,
                                            &sd) == ERROR_SUCCESS &&
                      ConvertSecurityDescriptorToStringSecurityDescriptorW(sd, SDDL_REVISION_1, kWhat, &text, nullptr);

    if (read)
    {
        out->label = base::Text::fromWide(text);
    }

    if (text)
    {
        LocalFree(text);
    }

    if (sd)
    {
        LocalFree(sd);
    }

    out->mode = modeOf(path);
    return read || fail(err, "cannot read the rights of " + path);
}
#else
bool Files::rightsOf(const std::string& path, Rights* out, std::string* err)
{
    const Place at(path);
    struct stat st{};

    if (!at.look(&st))
    {
        return fail(err, at.ok() ? errnoText() : at.why());
    }

    if (!S_ISREG(st.st_mode))
    {
        return fail(err, path + " is no file");
    }

    *out =
    {
        Place::copiedMode(st),
        std::int64_t(st.st_uid),
        std::int64_t(st.st_gid),
        {}
    };

#ifdef __linux__
    const int fd = at.openRead();
    char label[512];
    const ssize_t n = fd >= 0 ? ::fgetxattr(fd, kLabel, label, sizeof label) : -1;

    if (n > 0)
    {
        out->label.assign(label, std::size_t(n));
    }

    if (fd >= 0)
    {
        ::close(fd);
    }
#endif

    return true;
}
#endif

bool Files::guarded()
{
    return Place::guarded();
}

void Files::guardForTests(bool on)
{
    Place::guardForTests(on);
}

bool Files::makeRootOwnedDir(const std::string& dir, std::string* err)
{
    if (!Place::guarded())
    {
        return makePath(dir) || fail(err, "cannot create " + dir);
    }

    std::string why;
    if (existsAny(dir) && !base::TrustedPath::isTrusted(dir, &why) && !removeTree(dir, err))
    {
        return false;
    }

    if (!makePath(dir))
    {
        return fail(err, "cannot create " + dir);
    }

#ifdef _WIN32
    return base::TrustedPath::shareReadOnly(dir, err);
#else
    return setMode(dir, 0755) || fail(err, "cannot set the permissions of " + dir);
#endif
}

// Asked of what is already open, so nothing can be swapped after the answer. "" = nobody but root made it.
std::string Files::doubtAbout(const Source& in, const std::string& path)
{
    if (!Place::guarded())
    {
        return {};
    }

#ifdef _WIN32
    (void)in;
    std::string why;
    return base::TrustedPath::isTrusted(folderOf(path), &why) && base::TrustedPath::isTrusted(path, &why)
               ? std::string()
               : why;
#else
    return in.rootOnly() ? std::string() : path + " can be changed by somebody other than root";
#endif
}

bool Files::readRootOwned(const std::string& path, std::int64_t maxBytes, std::string* out, std::string* err)
{
    return read(path, maxBytes, true, out, err);
}

bool Files::readFileLimited(const std::string& path, std::int64_t maxBytes, std::string* out, std::string* err)
{
    return read(path, maxBytes, false, out, err);
}

bool Files::read(const std::string& path, std::int64_t maxBytes, bool rootOwned, std::string* out, std::string* err)
{
    if (isDir(path))
    {
        return fail(err, "cannot read " + path + ": file to open is a directory");
    }

    Source in(path);

    if (!in.why().empty())
    {
        return fail(err, "cannot read " + path + ": " + in.why());
    }

    if (const std::string doubt = rootOwned ? doubtAbout(in, path) : std::string(); !doubt.empty())
    {
        return fail(err, doubt);
    }

    std::error_code ec;
    const auto size = fs::file_size(Fs::path(path), ec);
    const auto tooBig = [&]
    {
        return fail(err, path + " is larger than " + std::to_string(maxBytes) + " bytes");
    };

    if (!ec && std::int64_t(size) > maxBytes)
    {
        return tooBig();
    }

    // read to the end, not to the stat size: /proc and pipes report 0
    out->clear();
    std::string buf(64 * 1024, '\0');
    std::ptrdiff_t n = 0;

    while ((n = in.read(buf.data(), buf.size())) > 0)
    {
        out->append(buf.data(), std::size_t(n));

        if (std::int64_t(out->size()) > maxBytes)
        {
            return tooBig();
        }
    }

    if (n < 0)
    {
        return fail(err, "cannot read " + path);
    }

    return true;
}

} // namespace updraft::uds
