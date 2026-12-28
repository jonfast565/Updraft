// +--------------------------------------------------------------------------------------------------+
// | File:        TempDir.h                                                                           |
// | Description: A new, empty folder under the system temp folder, removed with everything in it     |
// |              when this goes away.                                                                |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "Path.h"
#include "updraft/base/Fs.h"
#include "updraft/base/ScratchDir.h"

#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <memory>
#include <random>
#include <string>
#include <string_view>
#include <system_error>

namespace updraft::test
{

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

        std::error_code error;

        std::filesystem::create_directories(Path::of(Path::dirOf(t)), error);

        static const char digits[] = "abcdefghijklmnopqrstuvwxyz0123456789";
        std::random_device rd;
        for (int attempt = 0; attempt < 100; ++attempt)
        {
            for (std::size_t i = t.size() - 6; i < t.size(); ++i)
            {
                t[i] = digits[rd() % 36];
            }

            if (std::filesystem::create_directory(Path::of(t), error))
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
