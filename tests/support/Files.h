#pragma once
// Files and folders for the suites, on std::filesystem: the members and behaviour the suites relied on from Qt's
// file classes (a missing file has size 0 and no permissions, failures return false and never throw), with UTF-8
// std::string paths.
#include "updraft/base/Fs.h"

#include <algorithm>
#include <type_traits>
#include <cstring>
#include <cerrno>
#include <chrono>
#include <cstdlib>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <memory>
#include <random>
#include <utility>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

namespace updraft::test
{

class Path
{
public:
    static std::filesystem::path of(std::string_view p) { return base::Fs::path(std::string(p)); }

    static std::string text(const std::filesystem::path& p)
    {
        return base::Fs::utf8(p.generic_u8string());
    } // '/' on Windows too

    static std::string join(std::string_view dir, std::string_view name)
    {
        if (dir.empty())
        {
            return std::string(name);
        }

        if (!name.empty() && (name.front() == '/' || of(name).is_absolute()))
        {
            return std::string(name); // "/x", "C:/x"
        }

        return dir.back() == '/' ? std::string(dir) + std::string(name) : std::string(dir) + "/" + std::string(name);
    }

    static std::string fileName(std::string_view p)
    {
        const auto at = p.find_last_of('/');
        return std::string(at == std::string_view::npos ? p : p.substr(at + 1));
    }

    static std::string dirOf(std::string_view p)
    {
        const auto at = p.find_last_of('/');

        if (at == std::string_view::npos)
        {
            return ".";
        }

        return at == 0 ? "/" : std::string(p.substr(0, at));
    }
};

// Qt's permission bits (QFileDevice::Permission); Owner and User are the same bits here.
class Perm
{
public:
    enum Permission
    {
        ReadOwner = 0x4000,
        WriteOwner = 0x2000,
        ExeOwner = 0x1000,
        ReadUser = 0x0400,
        WriteUser = 0x0200,
        ExeUser = 0x0100,
        ReadGroup = 0x0040,
        WriteGroup = 0x0020,
        ExeGroup = 0x0010,
        ReadOther = 0x0004,
        WriteOther = 0x0002,
        ExeOther = 0x0001,
    };

    using Permissions = int;
    static constexpr std::pair<int, int> kBits[] =
    {
        {
            0400,
            ReadOwner
        },
        {
            0200,
            WriteOwner
        },
        {
            0100,
            ExeOwner
        },
        {
            0040,
            ReadGroup
        },
        {
            0020,
            WriteGroup
        },
        {
            0010,
            ExeGroup
        },
        {
            0004,
            ReadOther
        },
        {
            0002,
            WriteOther
        },
        {
            0001,
            ExeOther
        }
    };

    static std::filesystem::perms toStd(Permissions p)
    {
        using P = std::filesystem::perms;
        P out = P::none;

        if (p & (ReadOwner | ReadUser))
        {
            out |= P::owner_read;
        }

        if (p & (WriteOwner | WriteUser))
        {
            out |= P::owner_write;
        }

        if (p & (ExeOwner | ExeUser))
        {
            out |= P::owner_exec;
        }

        if (p & ReadGroup)
        {
            out |= P::group_read;
        }

        if (p & WriteGroup)
        {
            out |= P::group_write;
        }

        if (p & ExeGroup)
        {
            out |= P::group_exec;
        }

        if (p & ReadOther)
        {
            out |= P::others_read;
        }

        if (p & WriteOther)
        {
            out |= P::others_write;
        }

        if (p & ExeOther)
        {
            out |= P::others_exec;
        }

        return out;
    }

    // core's FileModes: POSIX mode bits and Qt permission bits.
    static Permissions permissionsFromMode(int mode)
    {
        Permissions p = 0;

        for (const auto& [bit, perm] : kBits)
        {
            if (mode & bit)
            {
                p |= perm;
            }
        }

        return p;
    }

    static int modeFromPermissions(Permissions p)
    {
        int m = 0;

        for (const auto& [bit, perm] : kBits)
        {
            if (p & perm)
            {
                m |= bit;
            }
        }

        return m;
    }

    static int normalizedMode(int mode, bool isDir) { return (isDir || (mode & 0111)) ? 0755 : 0644; }

    static Permissions fromStd(std::filesystem::perms s)
    {
        using P = std::filesystem::perms;
        Permissions out = 0;

        if ((s & P::owner_read) != P::none)
        {
            out |= ReadOwner | ReadUser;
        }

        if ((s & P::owner_write) != P::none)
        {
            out |= WriteOwner | WriteUser;
        }

        if ((s & P::owner_exec) != P::none)
        {
            out |= ExeOwner | ExeUser;
        }

        if ((s & P::group_read) != P::none)
        {
            out |= ReadGroup;
        }

        if ((s & P::group_write) != P::none)
        {
            out |= WriteGroup;
        }

        if ((s & P::group_exec) != P::none)
        {
            out |= ExeGroup;
        }

        if ((s & P::others_read) != P::none)
        {
            out |= ReadOther;
        }

        if ((s & P::others_write) != P::none)
        {
            out |= WriteOther;
        }

        if ((s & P::others_exec) != P::none)
        {
            out |= ExeOther;
        }

        return out;
    }

    static Permissions of(std::string_view path)
    {
        std::error_code ec;
        const auto st = std::filesystem::status(Path::of(path), ec);
        return ec || !std::filesystem::exists(st) ? 0 : fromStd(st.permissions());
    }

    static bool set(std::string_view path, Permissions p)
    {
        std::error_code ec;
        std::filesystem::permissions(Path::of(path), toStd(p), std::filesystem::perm_options::replace, ec);
        return !ec;
    }
};

class File : public Perm
{
public:
    enum OpenModeFlag
    {
        NotOpen = 0,
        ReadOnly = 0x1,
        WriteOnly = 0x2,
        ReadWrite = ReadOnly | WriteOnly,
        Append = 0x4,
        Truncate = 0x8,
        Text = 0x10,
        Unbuffered = 0x20,
        NewOnly = 0x40,
        ExistingOnly = 0x80,
    };

    using OpenMode = int;

    File() = default;

    explicit File(std::string path)
        : m_path(std::move(path))
    {}

    File(const File&) = delete;
    File& operator=(const File&) = delete;

    ~File() { close(); }

    void setFileName(std::string path)
    {
        close();
        m_path = std::move(path);
    }

    const std::string& fileName() const { return m_path; }

    bool open(OpenMode mode)
    {
        close();

        if ((mode & NewOnly) && exists())
        {
            return false;
        }

        if ((mode & ExistingOnly) && !exists())
        {
            return false;
        }

        const char* how = modeString(mode);

        if (!how)
        {
            return false;
        }

        std::error_code ec;
        if (std::filesystem::is_directory(m_path, ec))
        { // fopen opens one for reading; QFile does not
            m_error = "file to open is a directory";
            return false;
        }

        m_f = std::fopen(m_path.c_str(), how);
        m_error = m_f ? std::string() : std::string(std::strerror(errno));
        return m_f != nullptr;
    }

    std::string errorString() const { return m_error.empty() ? std::string("Unknown error") : m_error; }

    // Paths are UTF-8 here, so encoding a name for the OS changes nothing.
    static std::string encodeName(std::string_view name) { return std::string(name); }

    static std::string decodeName(std::string_view name) { return std::string(name); }

    bool isOpen() const { return m_f != nullptr; }

    void close()
    {
        if (m_f)
        {
            std::fclose(m_f);
        }

        m_f = nullptr;
    }

    bool flush() { return m_f && std::fflush(m_f) == 0; }

    std::int64_t write(std::string_view data)
    {
        if (!m_f)
        {
            return -1;
        }

        return std::int64_t(std::fwrite(data.data(), 1, data.size(), m_f));
    }

    std::int64_t write(const char* data, std::int64_t n) { return write(std::string_view(data, std::size_t(n))); }

    std::string readAll()
    {
        std::string out;

        if (!m_f)
        {
            return out;
        }

        char buf[65536];
        for (std::size_t n; (n = std::fread(buf, 1, sizeof buf, m_f)) > 0;)
        {
            out.append(buf, n);
        }

        return out;
    }

    std::string read(std::int64_t max)
    {
        std::string out(std::size_t(max > 0 ? max : 0), '\0');

        if (!m_f || max <= 0)
        {
            return {};
        }

        out.resize(std::fread(out.data(), 1, out.size(), m_f));
        return out;
    }

    std::string readLine()
    {
        std::string out;

        if (!m_f)
        {
            return out;
        }

        for (int c; (c = std::fgetc(m_f)) != EOF;)
        {
            out.push_back(char(c));

            if (c == '\n')
            {
                break;
            }
        }

        return out;
    }

    bool seek(std::int64_t pos) { return m_f && std::fseek(m_f, long(pos), SEEK_SET) == 0; }

    bool exists() const { return exists(m_path); }

    static bool exists(std::string_view path)
    {
        std::error_code ec;
        return std::filesystem::exists(Path::of(path), ec);
    }

    std::int64_t size() const { return size(m_path); }

    static std::int64_t size(std::string_view path)
    {
        std::error_code ec;
        const auto n = std::filesystem::file_size(Path::of(path), ec);
        return ec ? 0 : std::int64_t(n);
    }

    bool remove()
    {
        close();
        return remove(m_path);
    }

    static bool remove(std::string_view path)
    {
        std::error_code ec;
        return std::filesystem::is_directory(std::filesystem::symlink_status(Path::of(path), ec))
                   ? false
                   : std::filesystem::remove(Path::of(path), ec);
    }

    bool rename(const std::string& to)
    {
        close();

        if (!rename(m_path, to))
        {
            return false;
        }

        m_path = to;
        return true;
    }

    static bool rename(std::string_view from, std::string_view to)
    {
        std::error_code ec;

        if (exists(to))
        {
            return false; // as Qt: never over an existing file
        }

        std::filesystem::rename(Path::of(from), Path::of(to), ec);
        return !ec;
    }

    static bool copy(std::string_view from, std::string_view to)
    {
        std::error_code ec;

        if (exists(to))
        {
            return false;
        }

        return std::filesystem::copy_file(Path::of(from), Path::of(to), ec);
    }

    bool copy(std::string_view to) const { return copy(m_path, to); }

    static bool link(std::string_view target, std::string_view linkName)
    {
        std::error_code ec;
        std::filesystem::create_symlink(Path::of(target), Path::of(linkName), ec);
        return !ec;
    }

    bool link(std::string_view linkName) const { return link(m_path, linkName); }

    bool resize(std::int64_t n) { return resize(m_path, n); }

    static bool resize(std::string_view path, std::int64_t n)
    {
        std::error_code ec;
        std::filesystem::resize_file(Path::of(path), std::uintmax_t(n), ec);
        return !ec;
    }

    Permissions permissions() const { return Perm::of(m_path); }

    static Permissions permissions(std::string_view path) { return Perm::of(path); }

    bool setPermissions(Permissions p) { return Perm::set(m_path, p); }

    static bool setPermissions(std::string_view path, Permissions p) { return Perm::set(path, p); }

    static std::string symLinkTarget(std::string_view path)
    {
        std::error_code ec;
        const auto t = std::filesystem::read_symlink(Path::of(path), ec);

        if (ec)
        {
            return {};
        }

        // as QFileInfo gives it: absolute (a relative target is taken from the link's folder) and cleaned
        const auto abs = t.is_absolute() ? t : std::filesystem::absolute(Path::of(path), ec).parent_path() / t;
        return Path::text(abs.lexically_normal());
    }

private:
    static const char* modeString(OpenMode m)
    {
        const bool r = m & ReadOnly, w = m & WriteOnly, a = m & Append;

        if (a)
        {
            return r ? "a+b" : "ab";
        }

        if (r && w)
        {
            return (m & Truncate) ? "w+b" : "r+b";
        }

        if (w)
        {
            return "wb";
        }

        if (r)
        {
            return "rb";
        }

        return nullptr;
    }

    std::string m_path, m_error;
    std::FILE* m_f = nullptr;
};

class FileInfo : public Perm
{
public:
    FileInfo() = default;

    FileInfo(std::string path)
        : m_path(std::move(path))
    {}

    FileInfo(const char* path)
        : m_path(path)
    {}

    FileInfo(std::string_view dir, std::string_view name)
        : m_path(Path::join(dir, name))
    {}

    bool exists() const { return File::exists(m_path); }

    static bool exists(std::string_view path) { return File::exists(path); }

    bool isFile() const { return std::filesystem::is_regular_file(st()); }

    bool isDir() const { return std::filesystem::is_directory(st()); }

    bool isSymLink() const { return std::filesystem::is_symlink(lst()); }

    bool isExecutable() const { return (permissions() & (ExeUser | ExeGroup | ExeOther)) != 0; }

    bool isReadable() const { return (permissions() & (ReadUser | ReadGroup | ReadOther)) != 0; }

    bool isWritable() const { return (permissions() & (WriteUser | WriteGroup | WriteOther)) != 0; }

    std::int64_t size() const { return File::size(m_path); }

    Permissions permissions() const { return Perm::of(m_path); }

    std::string fileName() const { return Path::fileName(m_path); }

    std::string filePath() const { return m_path; }

    std::string absoluteFilePath() const { return base::Fs::absolutePath(m_path); }

    std::string canonicalFilePath() const
    {
        std::error_code ec;
        const auto p = std::filesystem::canonical(Path::of(m_path), ec);
        return ec ? std::string() : Path::text(p);
    }

    std::string path() const { return Path::dirOf(m_path); }

    std::string absolutePath() const { return Path::dirOf(absoluteFilePath()); }

    std::string suffix() const
    {
        const std::string n = fileName();
        const auto at = n.find_last_of('.');
        return at == std::string::npos ? std::string() : n.substr(at + 1);
    }

    std::string completeSuffix() const
    {
        const std::string n = fileName();
        const auto at = n.find('.');
        return at == std::string::npos ? std::string() : n.substr(at + 1);
    }

    std::string baseName() const
    {
        const std::string n = fileName();
        return n.substr(0, n.find('.'));
    }

    std::string completeBaseName() const
    {
        const std::string n = fileName();
        const auto at = n.find_last_of('.');
        return at == std::string::npos ? n : n.substr(0, at);
    }

    std::string symLinkTarget() const { return File::symLinkTarget(m_path); }

    bool isAbsolute() const { return Path::of(m_path).is_absolute(); }

    bool isRelative() const { return !isAbsolute(); }

    std::chrono::system_clock::time_point lastModified() const
    {
        std::error_code ec;
        const auto t = std::filesystem::last_write_time(Path::of(m_path), ec);

        if (ec)
        {
            return std::chrono::system_clock::time_point{};
        }

        const auto now = std::filesystem::file_time_type::clock::now(); // libc++ has no clock_cast
        return std::chrono::time_point_cast<std::chrono::system_clock::duration>(t - now +
                                                                                 std::chrono::system_clock::now());
    }

private:
    std::filesystem::file_status st() const
    {
        std::error_code ec;
        return std::filesystem::status(Path::of(m_path), ec);
    }

    std::filesystem::file_status lst() const
    {
        std::error_code ec;
        return std::filesystem::symlink_status(Path::of(m_path), ec);
    }

    std::string m_path;
};

class Dir
{
public:
    enum Filter
    {
        Dirs = 0x1,
        Files = 0x2,
        NoDotAndDotDot = 0x1000,
        Hidden = 0x100,
        System = 0x200,
        AllEntries = Dirs | Files,
        NoFilter = -1
    };

    using Filters = int;

    enum SortFlag
    {
        Name = 0x0,
        NoSort = -1
    };

    Dir()
        : m_path(".")
    {}

    Dir(std::string path)
        : m_path(std::move(path))
    {}

    Dir(const char* path)
        : m_path(path)
    {}

    std::string path() const { return m_path; }

    std::string absolutePath() const { return base::Fs::absolutePath(m_path); }

    std::string filePath(std::string_view name) const { return Path::join(m_path, name); }

    std::string absoluteFilePath(std::string_view name) const { return base::Fs::absolutePath(filePath(name)); }

    bool exists() const { return std::filesystem::is_directory(Path::of(m_path), ec()); }

    bool exists(std::string_view name) const { return File::exists(filePath(name)); }

    bool mkpath(std::string_view p) const { return base::Fs::makeDirs(filePath(p)); }

    bool mkdir(std::string_view p) const
    {
        std::error_code e;
        return std::filesystem::create_directory(Path::of(filePath(p)), e);
    }

    bool rmdir(std::string_view p) const
    {
        std::error_code e;
        return std::filesystem::is_directory(Path::of(filePath(p)), e) &&
               std::filesystem::remove(Path::of(filePath(p)), e);
    }

    bool remove(std::string_view name) const { return File::remove(filePath(name)); }

    bool rename(std::string_view from, std::string_view to) const { return File::rename(filePath(from), filePath(to)); }

    bool removeRecursively() const { return base::Fs::removeTree(m_path); }

    bool cd(std::string_view sub)
    {
        const std::string p = filePath(sub);

        if (!std::filesystem::is_directory(Path::of(p), ec()))
        {
            return false;
        }

        m_path = base::Fs::cleanPath(p);
        return true;
    }

    std::string relativeFilePath(std::string_view p) const
    {
        return Path::text(std::filesystem::path(Path::of(p)).lexically_relative(Path::of(m_path)));
    }

    // Names in this folder, sorted, without "." and "..": files and folders unless filters say otherwise; a name
    // filter is a glob with '*' (as "*.json").
    std::vector<std::string> entryList(Filters filters = AllEntries | NoDotAndDotDot) const
    {
        return entryList(std::vector<std::string>{}, filters);
    }

    std::vector<std::string> entryList(const std::vector<std::string>& names,
                                       Filters filters = AllEntries | NoDotAndDotDot, int = Name) const
    {
        std::vector<std::string> out;

        std::error_code e;
        for (const auto& d : std::filesystem::directory_iterator(Path::of(m_path), e))
        {
            const std::string n = Path::text(d.path().filename());

            if (!wanted(d, n, names, filters))
            {
                continue;
            }

            out.push_back(n);
        }

        std::sort(out.begin(), out.end());
        return out;
    }

    // One name filter. A template so that a braced list ({"*.uds"}) picks the list overload.
    template <class S, class = std::enable_if_t<std::is_convertible_v<const S&, std::string_view>>>
    std::vector<std::string> entryList(const S& name, Filters filters = AllEntries | NoDotAndDotDot) const
    {
        return entryList(std::vector<std::string>{ std::string(std::string_view(name)) }, filters);
    }

    bool isEmpty() const { return entryList().empty(); }

    // Without a trailing separator, as QDir gives it.
    static std::string tempPath()
    {
        std::string t = Path::text(std::filesystem::temp_directory_path(ec()));

        while (t.size() > 1 && (t.back() == '/' || t.back() == '\\'))
        {
            t.pop_back();
        }

        return t;
    }

    static std::string fromNativeSeparators(std::string p)
    {
#ifdef _WIN32
        for (char& c : p)
        {
            if (c == '\\')
            {
                c = '/';
            }
        }
#endif

        return p;
    }

    static std::string toNativeSeparators(std::string p)
    {
#ifdef _WIN32
        for (char& c : p)
        {
            if (c == '/')
            {
                c = '\\';
            }
        }
#endif

        return p;
    }

    static std::string currentPath() { return Path::text(std::filesystem::current_path(ec())); }

    static std::string homePath()
    {
        const char* h = std::getenv("HOME");

#ifdef _WIN32
        if (!h || !*h)
        {
            h = std::getenv("USERPROFILE"); // Windows sets no HOME
        }
#endif

        return h ? h : "";
    }

    static bool setCurrent(std::string_view p)
    {
        std::error_code e;
        std::filesystem::current_path(Path::of(p), e);
        return !e;
    }

    static std::string cleanPath(std::string_view p) { return base::Fs::cleanPath(p); }

    static Dir temp() { return Dir(tempPath()); }

    static Dir current() { return Dir(currentPath()); }

    static Dir root() { return Dir("/"); }

    static bool glob(std::string_view pat, std::string_view s)
    {
        std::size_t p = 0, i = 0, star = std::string_view::npos, mark = 0;

        while (i < s.size())
        {
            if (p < pat.size() && (pat[p] == '?' || pat[p] == s[i]))
            {
                ++p;
                ++i;
            }
            else if (p < pat.size() && pat[p] == '*')
            {
                star = p++;
                mark = i;
            }
            else if (star != std::string_view::npos)
            {
                p = star + 1;
                i = ++mark;
            }
            else
            {
                return false;
            }
        }

        while (p < pat.size() && pat[p] == '*')
        {
            ++p;
        }

        return p == pat.size();
    }

private:
    static std::error_code& ec()
    {
        thread_local std::error_code e;
        return e;
    }

    static bool wanted(const std::filesystem::directory_entry& d, const std::string& n,
                       const std::vector<std::string>& names, Filters f)
    {
        if (!(f & Hidden) && !n.empty() && n[0] == '.')
        {
            return false;
        }

        std::error_code e;
        const bool dir = d.is_directory(e);

        if (dir && !(f & Dirs))
        {
            return false;
        }

        if (!dir && !(f & Files))
        {
            return false;
        }

        if (names.empty())
        {
            return true;
        }

        for (const std::string& g : names)
        {
            if (glob(g, n))
            {
                return true;
            }
        }

        return false;
    }

    std::string m_path;
};

// Every file and folder under a folder, depth first; the order inside a folder is the file system's.
class DirIterator
{
public:
    enum IteratorFlag
    {
        NoIteratorFlags = 0,
        Subdirectories = 0x2,
        FollowSymlinks = 0x1
    };

    // As QDirIterator: filters pick files, folders, hidden and other entries (NoFilter: all of them), a name filter is
    // a glob on the entry's name, and Subdirectories walks into every folder that is not hidden (or is, with Hidden).
    DirIterator(std::string dir, std::vector<std::string> names, int filters = Dir::NoFilter,
                int flags = NoIteratorFlags)
        : m_dir(std::move(dir))
    {
        walk(Path::of(m_dir), names, filters, flags);
    }

    DirIterator(std::string dir, int filters, int flags)
        : DirIterator(std::move(dir), {}, filters, flags)
    {}

    explicit DirIterator(std::string dir, int flags = NoIteratorFlags)
        : DirIterator(std::move(dir), {}, Dir::NoFilter, flags)
    {}

    bool hasNext() const { return m_at < m_all.size(); }

    std::string next()
    {
        m_current = m_all[m_at++];
        return m_current;
    }

    std::string filePath() const { return m_current; }

    std::string fileName() const { return Path::fileName(m_current); }

    FileInfo fileInfo() const { return FileInfo(m_current); }

private:
    void walk(const std::filesystem::path& dir, const std::vector<std::string>& names, int filters, int flags)
    {
        std::error_code e;
        for (const auto& d : std::filesystem::directory_iterator(dir, e))
        {
            const std::string name = Path::text(d.path().filename());
            const bool hidden = !name.empty() && name[0] == '.';
            const bool isDir = d.is_directory(e);

            if (wanted(d, name, hidden, isDir, names, filters))
            {
                m_all.push_back(Path::text(d.path()));
            }

            const bool follow = !d.is_symlink(e) || (flags & FollowSymlinks);
            if (isDir && follow && (flags & Subdirectories) && (!hidden || (filters & Dir::Hidden)))
            {
                walk(d.path(), names, filters, flags);
            }
        }
    }

    static bool wanted(const std::filesystem::directory_entry& d, const std::string& name, bool hidden, bool isDir,
                       const std::vector<std::string>& names, int filters)
    {
        if (filters == Dir::NoFilter)
        {
            return matches(name, names);
        }

        std::error_code e;

        if (hidden && !(filters & Dir::Hidden))
        {
            return false;
        }

        const bool isFile = d.is_regular_file(e);
        if (isDir ? !(filters & Dir::Dirs) : isFile ? !(filters & Dir::Files) : !(filters & Dir::System))
        {
            return false;
        }

        return matches(name, names);
    }

    static bool matches(const std::string& name, const std::vector<std::string>& names)
    {
        return names.empty() || std::any_of(names.begin(), names.end(),
                                            [&](const std::string& g)
                                            {
                                                return Dir::glob(g, name);
                                            });
    }

    std::string m_dir, m_current;
    std::vector<std::string> m_all;
    std::size_t m_at = 0;
};

// A new, empty folder under the system temp folder, removed with everything in it when this goes away.
class TempDir
{
public:
    TempDir()
        : m_dir(std::make_unique<base::ScratchDir>())
    {}

    // QTemporaryDir(templatePath): a new folder named after the template, its trailing XXXXXX made unique.
    explicit TempDir(std::string templatePath)
        : m_named(make(std::move(templatePath)))
    {}

    ~TempDir()
    {
        if (!m_named.empty())
        {
            base::Fs::removeTree(m_named);
        }
    }

    TempDir(const TempDir&) = delete;
    TempDir& operator=(const TempDir&) = delete;

    bool isValid() const { return !path().empty(); }

    std::string path() const { return m_dir ? m_dir->path() : m_named; }

    std::string filePath(std::string_view name) const { return Path::join(path(), name); }

private:
    static std::string make(std::string t)
    {
        if (!t.ends_with("XXXXXX"))
        {
            t += "-XXXXXX";
        }

        std::error_code e;
        std::filesystem::create_directories(Path::of(Path::dirOf(t)), e);

        static const char digits[] = "abcdefghijklmnopqrstuvwxyz0123456789";
        std::random_device rd;
        for (int attempt = 0; attempt < 100; ++attempt)
        {
            for (std::size_t i = t.size() - 6; i < t.size(); ++i)
            {
                t[i] = digits[rd() % 36];
            }

            if (std::filesystem::create_directory(Path::of(t), e))
            {
                return t; // false when it already exists
            }
        }

        return {};
    }

    std::unique_ptr<base::ScratchDir> m_dir;
    std::string m_named;
};

} // namespace updraft::test
