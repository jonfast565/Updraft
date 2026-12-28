// +--------------------------------------------------------------------------------------------------+
// | File:        AtomicFile.h                                                                        |
// | Description: What QSaveFile did: write a sibling temp file, then rename it over the final name.  |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "Place.h"
#include "updraft/base/Fs.h"
#include "updraft/uds/Files.h"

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

// What QSaveFile did: write a sibling temp file, then rename it over the final name. A symlink at the name is written
// through to its target; an existing file's permissions are kept.
class AtomicFile
{
public:
    static std::string errnoText() { return std::strerror(errno); }

#if defined(__linux__)
    static constexpr const char* kLabel = "security.selinux";
#endif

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

    // QDir::cleanPath: '/' separated, no empty or "." parts, ".." folded where it can be, no trailing '/'.
    static std::string cleanPath(std::string path);

    // QFileInfo::path(): the folder part, "." when there is none.
    static std::string folderOf(const std::string& path);

private:
    static fs::file_status linkStatus(const std::string& p)
    {
        std::error_code ec;

        return fs::symlink_status(base::Fs::path(p), ec);
    }

    static int umaskMode();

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

        m_out.open(base::Fs::path(m_temp), std::ios::binary | std::ios::trunc);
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

    bool write(std::string_view data);

    bool commit();

    void cancel();

private:
    static std::string resolve(const std::string& path);

#ifdef _WIN32
    static bool makeShut(const std::string& file)
    {
        SECURITY_ATTRIBUTES who{ sizeof who, nullptr, FALSE };

        if (!ConvertStringSecurityDescriptorToSecurityDescriptorW(L"D:P(A;;FA;;;SY)(A;;FA;;;BA)(A;;FA;;;OW)",
                                                                  SDDL_REVISION_1, &who.lpSecurityDescriptor, nullptr))
        {
            return false;
        }

        const HANDLE handle = CreateFileW(base::Fs::path(file).c_str(), GENERIC_WRITE, 0, &who, CREATE_NEW,
                                          FILE_ATTRIBUTE_NORMAL, nullptr);

        LocalFree(who.lpSecurityDescriptor);

        if (handle == INVALID_HANDLE_VALUE)
        {
            return false;
        }

        CloseHandle(handle);
        return true;
    }

    // Those a new file gets there: an empty list of its own, and what its folder hands down.
    static bool takeFoldersRights(const std::string& file)
    {
        ACL none{};
        std::wstring name = base::Fs::path(file).wstring();

        return InitializeAcl(&none, sizeof none, ACL_REVISION) &&
               SetNamedSecurityInfoW(name.data(), SE_FILE_OBJECT,
                                     DACL_SECURITY_INFORMATION | UNPROTECTED_DACL_SECURITY_INFORMATION, nullptr,
                                     nullptr, &none, nullptr) == ERROR_SUCCESS;
    }

    static bool giveLabel(const std::string& file, const std::string& sddl)
    {
        PSECURITY_DESCRIPTOR sd = nullptr;

        if (!ConvertStringSecurityDescriptorToSecurityDescriptorW(base::Fs::path(sddl).c_str(), SDDL_REVISION_1, &sd,
                                                                  nullptr))
        {
            return false;
        }

        const std::wstring name = base::Fs::path(file).wstring();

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
    std::string m_temp;
    std::string m_why;
    int m_mode = 0644;
    bool m_open = false;
#ifdef _WIN32
    std::ofstream m_out;
#else
    int m_fd = -1;
#endif
};

} // namespace updraft::uds
