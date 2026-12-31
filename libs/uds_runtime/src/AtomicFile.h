// +--------------------------------------------------------------------------------------------------+
// | File:        AtomicFile.h                                                                        |
// | Description: What QSaveFile did: write a sibling temp file, then rename it over the final name.  |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Fs.h"
#include "updraft/uds/Files.h"

#include <cerrno>
#include <cstring>
#include <filesystem>
#include <memory>
#include <string>
#include <string_view>

namespace updraft::uds
{

namespace fs = std::filesystem;

// What QSaveFile did: write a sibling temp file, then rename it over the final name. A symlink at the name is written
// through to its target; an existing file's permissions are kept. How the file is opened, given its rights and put in
// place is a class for each system.
class AtomicFile
{
public:
    static std::string errnoText() { return std::strerror(errno); }

    static fs::file_status targetStatus(const std::string& p)
    {
        std::error_code ec;

        return fs::status(base::Fs::path(p), ec);
    }

    static bool isLink(const std::string& p) { return fs::is_symlink(linkStatus(p)); }

    static bool exists(const std::string& p)
    {
        return fs::exists(targetStatus(p));
    } // follows links: a dangling one is missing

    enum class Link
    {
        WriteThrough,
        Replace
    };

    // shut: nobody else can open it before it is whole
    static std::unique_ptr<AtomicFile> open(const std::string& path, Link link = Link::WriteThrough, bool shut = false);

    AtomicFile(const AtomicFile&) = delete;
    AtomicFile& operator=(const AtomicFile&) = delete;
    virtual ~AtomicFile() = default;

    // QSaveFile's rule: an existing file this process may not write is not replaced behind its back.
    virtual bool replacesReadOnly() const = 0;
    virtual bool write(std::string_view data) = 0;
    virtual bool commit() = 0;

    bool isOpen() const { return m_open; }

    const std::string& finalPath() const { return m_final; }

    const std::string& why() const { return m_why; }

    void setMode(int mode) { m_mode = mode; }

    void setRights(const Files::Rights& r)
    {
        m_mode = r.mode >= 0 ? r.mode : 0644;
        m_rights = &r;
    } // which has to outlive this

protected:
    AtomicFile(const std::string& path, Link link);

    static std::string tempSuffix();

    const Files::Rights* m_rights = nullptr;
    std::string m_final;
    std::string m_temp;
    std::string m_why;
    int m_mode = 0644;
    bool m_open = false;

private:
    static fs::file_status linkStatus(const std::string& p)
    {
        std::error_code ec;

        return fs::symlink_status(base::Fs::path(p), ec);
    }

    static std::string resolve(const std::string& path);
};

} // namespace updraft::uds
