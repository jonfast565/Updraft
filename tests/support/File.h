// +--------------------------------------------------------------------------------------------------+
// | File:        File.h                                                                              |
// | Description: Reads and writes files through an interface like QFile.                             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "Path.h"
#include "Perm.h"

#include <cerrno>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <string>
#include <string_view>
#include <system_error>

// Files and folders for the suites, on std::filesystem: the members and behaviour the suites relied on from Qt's
// file classes (a missing file has size 0 and no permissions, failures return false and never throw), with UTF-8
// std::string paths.

namespace updraft::test
{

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
        {
            // fopen opens one for reading; QFile does not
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
        const auto result = std::filesystem::file_size(Path::of(path), ec);

        return ec ? 0 : std::int64_t(result);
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
        const auto result = std::filesystem::read_symlink(Path::of(path), ec);

        if (ec)
        {
            return {};
        }

        // as QFileInfo gives it: absolute (a relative target is taken from the link's folder) and cleaned
        const auto abs =
            result.is_absolute() ? result : std::filesystem::absolute(Path::of(path), ec).parent_path() / result;

        return Path::text(abs.lexically_normal());
    }

private:
    static const char* modeString(OpenMode m)
    {
        const bool r = m & ReadOnly;
        const bool w = m & WriteOnly;

        const bool a = m & Append;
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

    std::string m_path;
    std::string m_error;
    std::FILE* m_f = nullptr;
};

} // namespace updraft::test
