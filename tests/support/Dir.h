// +--------------------------------------------------------------------------------------------------+
// | File:        Dir.h                                                                               |
// | Description: Lists and changes folders through an interface like QDir.                           |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "File.h"
#include "Path.h"
#include "updraft/base/Fs.h"

#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <string>
#include <string_view>
#include <system_error>
#include <type_traits>
#include <vector>

namespace updraft::test
{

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
        std::error_code error;

        return std::filesystem::create_directory(Path::of(filePath(p)), error);
    }

    bool rmdir(std::string_view p) const
    {
        std::error_code error;

        return std::filesystem::is_directory(Path::of(filePath(p)), error) &&
               std::filesystem::remove(Path::of(filePath(p)), error);
    }

    bool remove(std::string_view name) const { return File::remove(filePath(name)); }

    bool rename(std::string_view from, std::string_view to) const { return File::rename(filePath(from), filePath(to)); }

    bool removeRecursively() const { return base::Fs::removeTree(m_path); }

    bool cd(std::string_view sub)
    {
        const std::string text = filePath(sub);

        if (!std::filesystem::is_directory(Path::of(text), ec()))
        {
            return false;
        }

        m_path = base::Fs::cleanPath(text);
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

        std::error_code error;
        for (const auto& d : std::filesystem::directory_iterator(Path::of(m_path), error))
        {
            const std::string text = Path::text(d.path().filename());

            if (!wanted(d, text, names, filters))
            {
                continue;
            }

            out.push_back(text);
        }

        std::ranges::sort(out);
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
        std::string text = Path::text(std::filesystem::temp_directory_path(ec()));

        while (text.size() > 1 && (text.back() == '/' || text.back() == '\\'))
        {
            text.pop_back();
        }

        return text;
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
        std::error_code error;

        std::filesystem::current_path(Path::of(p), error);
        return !error;
    }

    static std::string cleanPath(std::string_view p) { return base::Fs::cleanPath(p); }

    static Dir temp() { return Dir(tempPath()); }

    static Dir current() { return Dir(currentPath()); }

    static Dir root() { return Dir("/"); }

    static bool glob(std::string_view pat, std::string_view s)
    {
        std::size_t p = 0;

        std::size_t i = 0;
        std::size_t star = std::string_view::npos;
        std::size_t mark = 0;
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
        thread_local std::error_code error;

        return error;
    }

    static bool wanted(const std::filesystem::directory_entry& d, const std::string& n,
                       const std::vector<std::string>& names, Filters f)
    {
        if (!(f & Hidden) && !n.empty() && n[0] == '.')
        {
            return false;
        }

        std::error_code error;
        const bool dir = d.is_directory(error);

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

} // namespace updraft::test
