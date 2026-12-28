// +--------------------------------------------------------------------------------------------------+
// | File:        BootRules.h                                                                         |
// | Description: The class BootRules                                                                 |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/NetNames.h"
#include "updraft/settings/SettingCheck.h"

namespace updraft::settings
{

class BootRules
{
    using Rules = SettingCheck;

public:
    static std::string file(const std::string& n)
    {
        return n[0] != '.' && Rules::word(n, "._-+", 255, "_-+") ? "" : "The name of a file in the downloads folder.";
    }

    static std::string hash(const std::string& h)
    {
        return base::NetNames::sha256(h) ? "" : "64 digits and letters a to f.";
    }

    static std::string share(const std::string& t)
    {
        const std::size_t slash = t.size() > 2 ? t.find('\\', 2) : std::string::npos;
        const bool good = t.starts_with("\\\\") && slash != std::string::npos &&
                          Rules::word(t.substr(2, slash - 2), ".-", 253, ".-") &&
                          Rules::word(t.substr(slash + 1), "-_.$", 80, "-_.$");

        return good ? "" : "As \\\\host\\name.";
    }

    static std::string plain(const std::string& t);
};

} // namespace updraft::settings
