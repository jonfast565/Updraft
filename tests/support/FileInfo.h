// +--------------------------------------------------------------------------------------------------+
// | File:        FileInfo.h                                                                          |
// | Description: What a path is and may be done with, asked the way QFileInfo is.                    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "File.h"
#include "Path.h"
#include "Perm.h"
#include "updraft/base/Fs.h"

#include <cerrno>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <string>
#include <string_view>
#include <system_error>

namespace updraft::test
{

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
        const auto canonical = std::filesystem::canonical(Path::of(m_path), ec);

        return ec ? std::string() : Path::text(canonical);
    }

    std::string path() const { return Path::dirOf(m_path); }

    std::string absolutePath() const { return Path::dirOf(absoluteFilePath()); }

    std::string suffix() const
    {
        const std::string text = fileName();
        const auto at = text.find_last_of('.');

        return at == std::string::npos ? std::string() : text.substr(at + 1);
    }

    std::string completeSuffix() const
    {
        const std::string text = fileName();
        const auto at = text.find('.');

        return at == std::string::npos ? std::string() : text.substr(at + 1);
    }

    std::string baseName() const
    {
        const std::string text = fileName();

        return text.substr(0, text.find('.'));
    }

    std::string completeBaseName() const
    {
        const std::string text = fileName();
        const auto at = text.find_last_of('.');

        return at == std::string::npos ? text : text.substr(0, at);
    }

    std::string symLinkTarget() const { return File::symLinkTarget(m_path); }

    bool isAbsolute() const { return Path::of(m_path).is_absolute(); }

    bool isRelative() const { return !isAbsolute(); }

    std::chrono::system_clock::time_point lastModified() const
    {
        std::error_code ec;
        const auto result = std::filesystem::last_write_time(Path::of(m_path), ec);

        if (ec)
        {
            return std::chrono::system_clock::time_point{};
        }

        const auto now = std::filesystem::file_time_type::clock::now(); // libc++ has no clock_cast

        return std::chrono::time_point_cast<std::chrono::system_clock::duration>(result - now +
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

} // namespace updraft::test
