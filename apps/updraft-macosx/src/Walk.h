// +--------------------------------------------------------------------------------------------------+
// | File:        Walk.h                                                                              |
// | Description: Every file and folder of a tree, folders before and after what is in them.          |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <cstring>
#include <CoreFoundation/CoreFoundation.h>
#include <dirent.h>
#include <fts.h>
#include <sys/stat.h>
#include <sys/xattr.h>
#include <unistd.h>
#include <string>

namespace updraft::macosx
{

// Every file and folder of a tree, folders before and after what is in them.
class Walk
{
public:
    explicit Walk(const std::string& path)
        : m_path(path)
    {
        char* const roots[] = { m_path.data(), nullptr };

        m_fts = fts_open(roots, FTS_PHYSICAL | FTS_NOCHDIR | FTS_XDEV, nullptr);
    }

    ~Walk()
    {
        if (m_fts)
        {
            fts_close(m_fts);
        }
    }

    Walk(const Walk&) = delete;
    Walk& operator=(const Walk&) = delete;

    FTSENT* next() { return m_fts ? fts_read(m_fts) : nullptr; }

private:
    std::string m_path;
    FTS* m_fts;
};

} // namespace updraft::macosx
