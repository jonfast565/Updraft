// +--------------------------------------------------------------------------------------------------+
// | File:        DirIterator.h                                                                       |
// | Description: Every file and folder under a folder, depth first; the order inside a folder is the |
// |              file system's.                                                                      |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "Dir.h"
#include "FileInfo.h"
#include "Path.h"

#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <string>
#include <system_error>
#include <vector>

namespace updraft::test
{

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
        std::error_code error;
        for (const auto& d : std::filesystem::directory_iterator(dir, error))
        {
            const std::string name = Path::text(d.path().filename());
            const bool hidden = !name.empty() && name[0] == '.';
            const bool isDir = d.is_directory(error);

            if (wanted(d, name, hidden, isDir, names, filters))
            {
                m_all.push_back(Path::text(d.path()));
            }

            const bool follow = !d.is_symlink(error) || (flags & FollowSymlinks);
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

        std::error_code error;

        if (hidden && !(filters & Dir::Hidden))
        {
            return false;
        }

        const bool isFile = d.is_regular_file(error);
        if (isDir ? !(filters & Dir::Dirs) : isFile ? !(filters & Dir::Files) : !(filters & Dir::System))
        {
            return false;
        }

        return matches(name, names);
    }

    static bool matches(const std::string& name, const std::vector<std::string>& names)
    {
        const auto files = [&](const std::string& g)
        {
            return Dir::glob(g, name);
        };

        return names.empty() || std::ranges::any_of(names, files);
    }

    std::string m_dir;
    std::string m_current;
    std::vector<std::string> m_all;
    std::size_t m_at = 0;
};

} // namespace updraft::test
