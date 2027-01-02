// +--------------------------------------------------------------------------------------------------+
// | File:        ProxmoxRules.h                                                                      |
// | Description: The checks for the address, name and token of a Proxmox server in the settings      |
// |              form.                                                                               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-02                                                                          |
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
        const auto parsedUrl = base::Url::parse(t);
        const bool plain = parsedUrl && !parsedUrl->host().empty() && parsedUrl->userInfo().empty() &&
                           !parsedUrl->hasQuery() && !parsedUrl->hasFragment() &&
                           (parsedUrl->path().empty() || parsedUrl->path() == "/");
        const bool here = parsedUrl && parsedUrl->scheme() == "http" &&
                          (parsedUrl->host() == "127.0.0.1" || parsedUrl->host() == "localhost");

        return plain && (parsedUrl->scheme() == "https" || here) ? "" : "An address like https://pve.example.org:8006.";
    }

    // For a browser: always with encryption, also on this computer.
    static std::string page(const std::string& t)
    {
        return t.starts_with("https:") ? url(t) : "An address like https://pve.example.org:8006.";
    }

    static std::string id(const std::string& t)
    {
        return Rules::word(t, "-_.", 64, "_") ? "" : "A name of letters, digits, - _ and .";
    }

    static std::string token(const std::string& t);
};

} // namespace updraft::settings
