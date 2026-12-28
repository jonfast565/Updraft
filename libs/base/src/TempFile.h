// +--------------------------------------------------------------------------------------------------+
// | File:        TempFile.h                                                                          |
// | Description: Writes the temp file for writeFileAtomic: flushed to disk, with the permissions of  |
// |              the file it replaces (else as Fs::Access says), so replacing a private file never   |
// |              widens it.                                                                          |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Fs.h"
#ifdef _WIN32
#include "updraft/base/TrustedPath.h"
#endif

#include <cctype>
#include <filesystem>
#include <fstream>
#ifdef _WIN32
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
        std::wstring wstring = to.wstring();
        const bool ok = SetNamedSecurityInfoW(wstring.data(), SE_FILE_OBJECT, what, nullptr, nullptr, dacl, nullptr) ==
                        ERROR_SUCCESS;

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

} // namespace updraft::base
