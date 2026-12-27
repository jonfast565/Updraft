#include "updraft/uds/SystemFolders.h"

#include "updraft/base/Text.h"

#include <algorithm>
#include <vector>

namespace updraft::uds
{

using base::Text;

namespace
{

// "*" is any one name. `whole`: everything below is the system's too.
struct Known
{
    const char* path;
    bool whole = false;
};

constexpr Known kKnown[] =
{
    {
        "/bin",
        true
    },
    {
        "/sbin",
        true
    },
    {
        "/lib",
        true
    },
    {
        "/lib64",
        true
    },
    {
        "/boot/grub",
        true
    },
    {
        "/boot/efi",
        true
    },
    {
        "/boot/loader",
        true
    },
    {
        "/dev",
        true
    },
    {
        "/proc",
        true
    },
    {
        "/sys",
        true
    },
    {
        "/usr/bin"
    },
    {
        "/usr/sbin"
    },
    {
        "/usr/lib"
    },
    {
        "/usr/lib64"
    },
    {
        "/usr/libexec"
    },
    {
        "/usr/include"
    },
    {
        "/usr/share"
    },
    {
        "/usr/local/bin"
    },
    {
        "/usr/local/sbin"
    },
    {
        "/usr/local/lib"
    },
    {
        "/usr/local/share"
    },
    {
        "/usr/local/etc"
    },
    {
        "/etc/systemd/system"
    },
    {
        "/etc/ssh"
    },
    {
        "/etc/pam.d"
    },
    {
        "/var/lib/dpkg"
    },
    {
        "/var/log"
    },
    {
        "/var/cache"
    },
    {
        "/var/spool"
    },
    {
        "/var/db"
    },
    {
        "/home/*"
    },
    {
        "/root"
    },
    {
        "/opt"
    },
    {
        "/srv"
    },
    {
        "/mnt"
    },
    {
        "/media"
    },
    {
        "/run/systemd"
    },
    {
        "/tmp"
    },
    {
        "/var/tmp"
    },
    {
        "/opt/homebrew"
    },
    {
        "/boot/system/packages",
        true
    },
    {
        "/boot/system/non-packaged/apps"
    },
    {
        "/boot/home/config/settings"
    },
    {
        "/boot/home/config/non-packaged/apps"
    },
    {
        "/home/*/.ssh"
    },
    {
        "/home/*/.config"
    },
    {
        "/home/*/.local/share"
    },
    {
        "/home/*/.local/bin"
    },
    {
        "/home/*/documents"
    },
    {
        "/home/*/desktop"
    },
    {
        "/root/.ssh"
    },
    {
        "/system",
        true
    },
    {
        "/library/application support"
    },
    {
        "/library/launchdaemons"
    },
    {
        "/library/launchagents"
    },
    {
        "/library/frameworks"
    },
    {
        "/library/preferences"
    },
    {
        "/library/keychains"
    },
    {
        "/applications"
    },
    {
        "/users/*"
    },
    {
        "/users/*/library/application support"
    },
    {
        "/users/*/library/preferences"
    },
    {
        "/users/*/library/keychains"
    },
    {
        "/users/*/documents"
    },
    {
        "/users/*/desktop"
    },
    {
        "/users/*/.ssh"
    },
    {
        "/volumes/*"
    },
    {
        "/private/etc"
    },
    {
        "/private/var/db"
    },
    {
        "/private/var/log"
    },
    {
        "/private/tmp"
    },
    {
        "*:/windows",
        true
    },
    {
        "*:/program files/common files"
    },
    {
        "*:/program files (x86)/common files"
    },
    {
        "*:/programdata/microsoft",
        true
    },
    {
        "*:/users/*/appdata/roaming/microsoft"
    },
    {
        "*:/users/*/appdata/local/microsoft"
    },
    {
        "*:/users/*/documents"
    },
    {
        "*:/users/*/desktop"
    },
    {
        "*:/users/*/.ssh"
    },
    {
        "/*/system folder",
        true
    },
};

bool sameName(const std::string& known, const std::string& name)
{
    if (known == "*:")
    {
        return name.size() == 2 && name[1] == ':';
    }

    return known == "*" || known == name;
}

} // namespace

bool SystemFolders::isOne(std::string_view path)
{
    const std::string clean = Text::lower(Text::replaceAll(path, "\\", "/"));
    std::vector<std::string> parts;

    for (std::string& p : Text::split(clean, '/'))
    {
        if (!p.empty() && p != ".")
        {
            parts.push_back(std::move(p));
        }
    }

    if (parts.empty())
    {
        return true;
    }

    return std::any_of(std::begin(kKnown), std::end(kKnown),
                       [&](const Known& k)
                       {
                           std::vector<std::string> known;

                           for (std::string& p : Text::split(k.path, '/'))
                           {
                               if (!p.empty())
                               {
                                   known.push_back(std::move(p));
                               }
                           }

                           if (parts.size() > known.size() && !k.whole)
                           {
                               return false;
                           }

                           const std::size_t n = std::min(parts.size(), known.size());
                           for (std::size_t i = 0; i < n; ++i)
                           {
                               if (!sameName(known[i], parts[i]))
                               {
                                   return false;
                               }
                           }

                           return true;
                       });
}

} // namespace updraft::uds
