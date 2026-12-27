// +--------------------------------------------------------------------------------------------------+
// | File:        ProfileCheck.h                                                                      |
// | Description: The rules for one profile, field by field.                                          |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/fleet/BootProfile.h"
#include "updraft/fleet/FileRef.h"
#include "updraft/fleet/Netboot.h"

#include <algorithm>

namespace updraft::fleet
{

// The rules for one profile, field by field.
class ProfileCheck
{
    static bool lowerHex(std::string_view s, std::size_t n)
    {
        const auto matches = [](char c)
        {
            return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f');
        };

        return s.size() == n && std::all_of(s.begin(), s.end(), matches);
    }

public:
    explicit ProfileCheck(const BootProfile& p)
        : m_p(p)
    {}

    FieldProblems run();

private:
    void need(bool ok, const std::string& field, const std::string& text)
    {
        if (!ok)
        {
            m_out.push_back({ field, text });
        }
    }

    static bool unicast(const std::string& mac)
    {
        return std::string_view("02468ace").find(mac[1]) != std::string_view::npos && mac != "00:00:00:00:00:00";
    }

    void sha(const std::string& key, const FileRef& f)
    {
        need(lowerHex(f.sha256, 64), key + ".sha256", "needs its sha256: 64 digits, 0-9 and a-f");
    }

    void file(const Netboot::FileSlot& slot);

    std::string needs() const;

    std::string agentText() const
    {
        if (m_p.windows())
        {
            return "must name the agent's .zip or .msi";
        }

        return m_p.proxmox() ? "must name the agent's .deb" : "must name the agent's .deb or .rpm";
    }

    // WinPE gets every driver file under its own name in one folder, so a name appears once.
    void drivers();

    const BootProfile& m_p;
    FieldProblems m_out;
};

} // namespace updraft::fleet
