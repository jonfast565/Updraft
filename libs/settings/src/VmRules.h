// +--------------------------------------------------------------------------------------------------+
// | File:        VmRules.h                                                                           |
// | Description: The class VmRules                                                                   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Text.h"
#include "updraft/fleet/Vms.h"
#include "updraft/settings/SettingCheck.h"

namespace updraft::settings
{

class VmRules
{
    using Rules = SettingCheck;

public:
    static std::string name(const std::string& n)
    {
        return fleet::Vms::validName(n) ? "" : "At most 40 lower-case letters, digits and -, starting with a letter.";
    }

    static bool ends(const std::string& file, std::initializer_list<const char*> with);

    static std::string volume(const std::string& t);

    static bool word(std::string_view t, std::size_t most = 1000) { return Rules::word(t, "_.-", most, "_"); }

    static bool letters(std::string_view t) { return Rules::word(t, "", 15, ""); }

    // `prefix` and a name of `most` characters without control characters.
    static bool named(const std::string& t, const std::string& prefix, std::size_t most);

    static bool numberTo(const std::string& t, int most)
    {
        std::int64_t n = 0;

        return !t.empty() && t.size() <= 4 && base::Text::toInt64(t, &n) && n >= 0 && n <= most && t[0] != '+' &&
               t[0] != '-';
    }

    static bool fusion(const std::string& t)
    {
        return t == "nat" || t == "hostonly" || t == "bridged" ||
               (t.starts_with("vmnet") && t.size() <= 8 && numberTo(t.substr(5), 999));
    }

    static bool utm(const std::string& t)
    {
        return t == "shared" || t == "host" || (t.starts_with("bridged:") && letters(t.substr(8)));
    }

    static bool libvirt(const std::string& t)
    {
        return t == "user" || (t.starts_with("bridge:") && word(t.substr(7), 15));
    }

    static bool hyperv(const std::string& t)
    {
        return named(t, "", 64) && t.find_first_of("*?[]`") == std::string::npos;
    }

    static bool tart(const std::string& t) { return utm(t) && t != "bridged:list"; }

    static bool virtualbox(const std::string& t)
    {
        return t == "nat" || named(t, "natnetwork:", 128) || named(t, "hostonly:", 128) ||
               named(t, "hostonlynet:", 128) || named(t, "bridged:", 128);
    }

    static bool proxmox(const std::string& t)
    {
        const std::size_t colon = t.find(':');
        const std::string tag = colon == std::string::npos ? "1" : t.substr(colon + 1);

        return word(t.substr(0, colon), 15) && tag[0] != '0' && numberTo(tag, 4094);
    }

    static bool qemu(const std::string& t) { return t == "user"; }
};

} // namespace updraft::settings
