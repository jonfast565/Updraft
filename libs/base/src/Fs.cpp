#include "updraft/base/Fs.h"
#include "updraft/base/Text.h"
#include <vector>
#include <cctype>
#include <algorithm>

#include <chrono>
#include <filesystem>
#include <fstream>
#include <random>
#include <thread>

#ifdef _WIN32
#include "updraft/base/TrustedPath.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <aclapi.h>
#else
#include <cerrno>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace fs = std::filesystem;

namespace updraft::base
{

namespace
{

// Writes the temp file for writeFileAtomic: flushed to disk, with the permissions of the file it replaces (else as
// Fs::Access says), so replacing a private file never widens it.
class TempFile
{
public:
#ifdef _WIN32
    // Windows has no mode bits: a private file gets the owner-only access list (TrustedPath), a replaced one the list
    // of the file it replaces, a new shared one what its folder passes on.
    static bool write(const fs::path& tmp, const fs::path& target, std::string_view data, Fs::Access access)
    {
        {
            std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
            out.write(data.data(), static_cast<std::streamsize>(data.size()));
            out.flush();

            if (!out)
            {
                return false;
            }
        }

        std::error_code ec;
        const bool exists = fs::exists(target, ec);
        if (exists && access != Fs::Access::Private)
        {
            return copyAccess(target, tmp);
        }

        if (access == Fs::Access::KeepOrShared)
        {
            return true;
        }

        return TrustedPath::restrictToOwner(Fs::utf8(tmp), nullptr);
    }

    static bool copyAccess(const fs::path& from, const fs::path& to)
    {
        PACL dacl = nullptr;
        PSECURITY_DESCRIPTOR sd = nullptr;

        if (GetNamedSecurityInfoW(from.c_str(), SE_FILE_OBJECT, DACL_SECURITY_INFORMATION, nullptr, nullptr, &dacl,
                                  nullptr, &sd) != ERROR_SUCCESS)
        {
            return false;
        }

        SECURITY_DESCRIPTOR_CONTROL control = 0;
        DWORD revision = 0;
        GetSecurityDescriptorControl(sd, &control, &revision);
        const SECURITY_INFORMATION what =
            DACL_SECURITY_INFORMATION | ((control & SE_DACL_PROTECTED) ? PROTECTED_DACL_SECURITY_INFORMATION
                                                                       : UNPROTECTED_DACL_SECURITY_INFORMATION);
        std::wstring p = to.wstring();
        const bool ok =
            SetNamedSecurityInfoW(p.data(), SE_FILE_OBJECT, what, nullptr, nullptr, dacl, nullptr) == ERROR_SUCCESS;
        LocalFree(sd);
        return ok;
    }
#else
    static bool write(const fs::path& tmp, const fs::path& target, std::string_view data, Fs::Access access)
    {
        struct stat st{};
        const bool exists = ::stat(target.c_str(), &st) == 0;
        // a new shared file gets 0666 less the umask from open() itself; otherwise the mode is set exactly
        const bool byUmask = !exists && access == Fs::Access::KeepOrShared;
        const mode_t mode = access == Fs::Access::Private ? 0600
                            : exists                      ? (st.st_mode & 07777)
                            : byUmask                     ? 0666
                                                          : 0600;
        const int fd = ::open(tmp.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, mode);

        if (fd < 0)
        {
            return false;
        }

        bool ok = byUmask || ::fchmod(fd, mode) == 0; // the umask may have narrowed an exact mode

        for (std::size_t done = 0; ok && done < data.size();)
        {
            const ssize_t n = ::write(fd, data.data() + done, data.size() - done);

            if (n < 0 && errno == EINTR)
            {
                continue;
            }

            ok = n > 0;

            if (ok)
            {
                done += static_cast<std::size_t>(n);
            }
        }

        ok = ok && ::fsync(fd) == 0;
        return ::close(fd) == 0 && ok;
    }
#endif
};

#ifdef _WIN32
// Windows refuses to replace or delete a file another program has open unless it opened the file with FILE_SHARE_DELETE,
// which the C++ streams do not: readers here share it, and a replace waits a moment for other readers (a scanner).
class SharedFile
{
public:
    // Up to `max` bytes, then false: `tooLarge` says which.
    static bool read(const fs::path& p, std::size_t max, std::string* data, bool* tooLarge)
    {
        HANDLE h = CreateFileW(p.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
                               OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);

        if (h == INVALID_HANDLE_VALUE)
        {
            return false;
        }

        char buf[65536];
        DWORD got = 0;
        bool ok = true;

        while ((ok = ReadFile(h, buf, sizeof buf, &got, nullptr) != 0) && got > 0)
        {
            data->append(buf, got);

            if (data->size() > max)
            {
                *tooLarge = true;
                ok = false;
                break;
            }
        }

        CloseHandle(h);
        return ok;
    }

    static void replace(const fs::path& from, const fs::path& to, std::error_code& ec)
    {
        for (int tries = 0; tries < 50; ++tries)
        {
            fs::rename(from, to, ec);

            if (!ec || ec.value() != ERROR_ACCESS_DENIED && ec.value() != ERROR_SHARING_VIOLATION)
            {
                return;
            }

            std::this_thread::sleep_for(std::chrono::milliseconds(20));
        }
    }
};
#endif

fs::path utf8Path(const std::string& p)
{
    return Fs::path(p);
}

bool fail(std::string* err, std::string why)
{
    if (err)
    {
        *err = std::move(why);
    }

    return false;
}

} // namespace

// Forward slashes on Windows too (the generic form): one spelling of a path across the platforms, as Qt gave.
// Names come from the network, from packages and from disks. The standard library throws on Windows for one that is not
// Unicode; here what cannot be read becomes U+FFFD, a name that no such file has.
#ifdef _WIN32
fs::path Fs::path(const std::string& utf8)
{
    const int n = MultiByteToWideChar(CP_UTF8, 0, utf8.data(), int(utf8.size()), nullptr, 0);
    std::wstring wide(std::size_t(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, utf8.data(), int(utf8.size()), wide.data(), n);
    return fs::path(wide);
}

std::string Fs::utf8(const fs::path& p)
{
    const std::wstring wide = p.generic_wstring();
    const int n = WideCharToMultiByte(CP_UTF8, 0, wide.data(), int(wide.size()), nullptr, 0, nullptr, nullptr);
    std::string utf8(std::size_t(n), '\0');
    WideCharToMultiByte(CP_UTF8, 0, wide.data(), int(wide.size()), utf8.data(), n, nullptr, nullptr);
    return utf8;
}
#else
fs::path Fs::path(const std::string& utf8)
{
    return fs::path(utf8);
}

std::string Fs::utf8(const fs::path& p)
{
    return p.generic_string();
}
#endif

bool Fs::isAbsolute(const std::string& p)
{
    return path(p).has_root_directory();
}

bool Fs::ownerCanExecute(const fs::path& p, const fs::file_status& st)
{
#ifdef _WIN32
    (void)st;
    const std::string ext = Text::lower(utf8(p.extension()));
    return ext == ".exe" || ext == ".com" || ext == ".bat" || ext == ".cmd" || ext == ".ps1";
#else
    (void)p;
    return (st.permissions() & fs::perms::owner_exec) != fs::perms::none;
#endif
}

bool Fs::existsAny(const std::string& path)
{
    std::error_code ec;
    return fs::symlink_status(utf8Path(path), ec).type() != fs::file_type::not_found && !ec;
}

std::optional<std::string> Fs::readFile(const std::string& path, std::size_t maxBytes, std::string* err)
{
#ifdef _WIN32
    std::string shared;
    bool tooLarge = false;

    if (SharedFile::read(utf8Path(path), maxBytes, &shared, &tooLarge))
    {
        return shared;
    }

    if (tooLarge)
    {
        fail(err, path + " is larger than " + std::to_string(maxBytes) + " bytes");
        return std::nullopt;
    }

    fail(err, "cannot open " + path);
    return std::nullopt;
#else
    std::ifstream in(utf8Path(path), std::ios::binary);

    if (!in)
    {
        fail(err, "cannot open " + path);
        return std::nullopt;
    }

    std::string data;

    char buf[65536];
    while (in.read(buf, sizeof buf) || in.gcount() > 0)
    {
        data.append(buf, static_cast<std::size_t>(in.gcount()));

        if (data.size() > maxBytes)
        {
            fail(err, path + " is larger than " + std::to_string(maxBytes) + " bytes");
            return std::nullopt;
        }
    }

    if (in.bad())
    {
        fail(err, "cannot read " + path);
        return std::nullopt;
    }

    // A folder opens like a file, and is no empty one.
    std::error_code ec;
    if (in.bad() || (data.empty() && std::filesystem::is_directory(utf8Path(path), ec)))
    {
        fail(err, "cannot read " + path);
        return std::nullopt;
    }

    return data;
#endif
}

std::optional<std::string> Fs::readRegular(const std::string& path, std::size_t maxBytes, std::string* err)
{
#ifdef _WIN32
    return readFile(path, maxBytes, err); // no pipe has a name among files
#else
    const int fd = ::open(path.c_str(), O_RDONLY | O_NONBLOCK | O_CLOEXEC | O_NOCTTY);

    if (fd < 0)
    {
        fail(err, "cannot open " + path);
        return std::nullopt;
    }

    struct stat st{};
    std::optional<std::string> data;

    if (::fstat(fd, &st) == 0 && S_ISREG(st.st_mode))
    {
        data.emplace();
    }
    else
    {
        fail(err, path + " is not a file");
    }

    char buf[65536];
    for (ssize_t n = 1; data && n != 0;)
    {
        n = ::read(fd, buf, sizeof buf);

        if (n < 0 && errno == EINTR)
        {
            continue;
        }

        if (n > 0)
        {
            data->append(buf, std::size_t(n));
        }

        if (n < 0)
        {
            fail(err, "cannot read " + path);
            data.reset();
        }
        else if (data->size() > maxBytes)
        {
            fail(err, path + " is larger than " + std::to_string(maxBytes) + " bytes");
            data.reset();
        }
    }

    ::close(fd);
    return data;
#endif
}

std::optional<std::string> Fs::readPrefix(const std::string& path, std::size_t n)
{
#ifdef _WIN32
    std::string shared;
    bool tooLarge = false;
    if (SharedFile::read(utf8Path(path), n, &shared, &tooLarge) || tooLarge)
    {
        return shared.substr(0, n);
    }

    return std::nullopt;
#else
    std::ifstream in(utf8Path(path), std::ios::binary);

    if (!in)
    {
        return std::nullopt;
    }

    std::string s(n, '\0');
    in.read(s.data(), static_cast<std::streamsize>(n));

    if (in.bad())
    {
        return std::nullopt;
    }

    s.resize(static_cast<std::size_t>(in.gcount()));
    return s;
#endif
}

bool Fs::writeFileAtomic(const std::string& path, std::string_view data, std::string* err)
{
    return writeFileAtomic(path, data, Access::KeepOrPrivate, err);
}

bool Fs::writeFileAtomic(const std::string& path, std::string_view data, Access access, std::string* err)
{
    const fs::path target = utf8Path(path);
    std::random_device rd;
    fs::path tmp = target;
    tmp += ".tmp-" + std::to_string(rd());

    if (!TempFile::write(tmp, target, data, access))
    {
        std::error_code ec;
        fs::remove(tmp, ec);
        return fail(err, "cannot write " + tmp.string());
    }

    std::error_code ec;
#ifdef _WIN32
    SharedFile::replace(tmp, target, ec);
#else
    fs::rename(tmp, target, ec);
#endif

    if (ec)
    {
        const std::string why = ec.message();
        fs::remove(tmp, ec);
        return fail(err, "cannot replace " + path + ": " + why);
    }

    return true;
}

bool Fs::makeDirs(const std::string& dir, std::string* err)
{
    std::error_code ec;
    fs::create_directories(utf8Path(dir), ec);

    if (ec)
    {
        return fail(err, "cannot create " + dir + ": " + ec.message());
    }

    return true;
}

ScratchDir::ScratchDir()
{
    std::error_code ec;
    const fs::path base = fs::temp_directory_path(ec);

    if (ec)
    {
        return;
    }

    std::random_device rd;
    for (int attempt = 0; attempt < 16; ++attempt)
    {
        const fs::path dir = base / ("updraft-" + std::to_string(rd()) + "-" + std::to_string(rd()));

        if (!fs::create_directory(dir, ec) || ec)
        {
            continue; // false: someone else's; try another name
        }

#ifdef _WIN32
        TrustedPath::restrictToOwner(Fs::utf8(dir), nullptr);
#else
        fs::permissions(dir, fs::perms::owner_all, fs::perm_options::replace, ec);
#endif
        m_path = Fs::utf8(dir);
        return;
    }
}

ScratchDir::~ScratchDir()
{
    if (m_path.empty())
    {
        return;
    }

    std::error_code ec;
    fs::remove_all(Fs::path(m_path), ec);
}

bool Fs::remove(const std::string& path)
{
    std::error_code ec;
    const fs::path p = Fs::path(path);

    if (fs::is_directory(fs::symlink_status(p, ec)))
    {
        return false;
    }

    fs::remove(p, ec);
    return !existsAny(path);
}

bool Fs::removeTree(const std::string& path)
{
    std::error_code ec;
    fs::remove_all(Fs::path(path), ec);
    return !existsAny(path);
}

// `dir`, or the nearest parent that exists, so a folder not made yet still names its volume.
std::filesystem::path Fs::existingParent(const std::string& dir)
{
    std::error_code ec;
    fs::path d = Fs::path(dir);

    while (!d.empty() && !fs::exists(d, ec))
    {
        const fs::path up = d.parent_path();

        if (up == d)
        {
            break;
        }

        d = up;
    }

    if (d.empty())
    {
        d = fs::current_path(ec).root_path();
    }

    return d;
}

std::int64_t Fs::freeBytes(const std::string& dir)
{
    std::error_code ec;
    const fs::space_info s = fs::space(existingParent(dir), ec);
    return ec ? -1 : std::int64_t(s.available);
}

std::string Fs::cleanPath(std::string_view in)
{
    if (in.empty())
    {
        return {};
    }

    std::string p(in);
#ifdef _WIN32
    std::replace(p.begin(), p.end(), '\\', '/');
    const bool unc =
        p.size() > 2 && p[0] == '/' && p[1] == '/' && p[2] != '/'; // "//server..."; a bare "//" is the root
#else
    const bool unc = false;
#endif
    // the root: "/", "//" (UNC on Windows), or "C:/"; then segments
    std::string root;
    std::size_t i = 0;

    if (unc)
    {
        root = "//";
        i = 2;
    }
    else if (p[0] == '/')
    {
        root = "/";
        i = 1;
    }
#ifdef _WIN32
    else if (p.size() > 1 && p[1] == ':' && std::isalpha(static_cast<unsigned char>(p[0])))
    {
        root = p.substr(0, 2);
        i = 2;

        if (p.size() > 2 && p[2] == '/')
        {
            root += '/';
            i = 3;
        }
    }
#endif

    std::vector<std::string> parts;

    while (i <= p.size())
    {
        const std::size_t slash = std::min(p.find('/', i), p.size());
        const std::string seg = p.substr(i, slash - i);
        i = slash + 1;

        if (seg.empty() || seg == ".")
        {
            continue;
        }

        if (seg == "..")
        {
            if (!parts.empty() && parts.back() != "..")
            {
                parts.pop_back();
                continue;
            } // else kept, as Qt kept it ("/..")
        }

        parts.push_back(seg);
    }

    if (unc && parts.empty())
    {
        root = "/"; // "//server/.." names no server: the root
    }

#ifdef _WIN32
    // a relative name that would read as a drive ("./a:x") keeps its "./"
    const bool driveLike = root.empty() && !parts.empty() && parts[0].size() > 1 && parts[0][1] == ':' &&
                           std::isalpha(static_cast<unsigned char>(parts[0][0]));
    if (driveLike)
    {
        root = "./";
    }
#endif

    std::string out = root;

    for (std::size_t k = 0; k < parts.size(); ++k)
    {
        out += (k ? "/" : "") + parts[k];
    }

    if (out.empty())
    {
        return ".";
    }

    return out;
}

std::string Fs::absolutePath(std::string_view in)
{
    const std::filesystem::path given = path(std::string(in));
    std::error_code ec;

#ifdef _WIN32
    // as the system reads it (GetFullPathNameW): "/x" on the current drive, ".." above a root and trailing dots dropped
    const std::filesystem::path full = std::filesystem::absolute(given, ec);
    if (!ec)
    {
        std::string out = cleanPath(utf8(full));

        if (out.size() > 1 && out[1] == ':')
        {
            out[0] = char(std::toupper(static_cast<unsigned char>(out[0]))); // "C:", as Windows writes it
        }

        return out;
    }
#endif

    if (given.is_absolute())
    {
        return cleanPath(in);
    }

    const std::filesystem::path cwd = std::filesystem::current_path(ec);
    return cleanPath(utf8(cwd) + "/" + std::string(in));
}

} // namespace updraft::base
