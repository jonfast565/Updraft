// +--------------------------------------------------------------------------------------------------+
// | File:        ProxmoxRules.h                                                                      |
// | Description: The checks for the address, name and token of a Proxmox server in the settings      |
// |              form.                                                                               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Url.h"
#include "updraft/settings/SettingCheck.h"

namespace updraft::settings
{

class ProxmoxRules
{
    using Rules = SettingCheck;

public:
    static std::string url(const std::string& t)
    {
        const auto u = base::Url::parse(t);
        const bool plain = u && !u->host().empty() && u->userInfo().empty() && !u->hasQuery() && !u->hasFragment() &&
                           (u->path().empty() || u->path() == "/");
        const bool here = u && u->scheme() == "http" && (u->host() == "127.0.0.1" || u->host() == "localhost");
        return plain && (u->scheme() == "https" || here) ? "" : "An address like https://pve.example.org:8006.";
    }

    static std::string id(const std::string& t)
    {
        return Rules::word(t, "-_.", 64, "_") ? "" : "A name of letters, digits, - _ and .";
    }

    static std::string token(const std::string& t);
};

} // namespace updraft::settings
