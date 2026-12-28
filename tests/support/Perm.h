// +--------------------------------------------------------------------------------------------------+
// | File:        Perm.h                                                                              |
// | Description: Qt's permission bits (QFileDevice::Permission); Owner and User are the same bits    |
// |              here.                                                                               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "Path.h"

#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <string_view>
#include <system_error>
#include <utility>

namespace updraft::test
{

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
        Permissions permissions = 0;

        for (const auto& [bit, perm] : kBits)
        {
            if (mode & bit)
            {
                permissions |= perm;
            }
        }

        return permissions;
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

} // namespace updraft::test
