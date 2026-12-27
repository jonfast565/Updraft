// +--------------------------------------------------------------------------------------------------+
// | File:        Wake.h                                                                              |
// | Description: The hardware addresses one machine sends Wake-on-LAN packets to.                    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"
#include "updraft/fleet/Export.h"

#include <string>
#include <string_view>
#include <vector>

namespace updraft::fleet
{

// The hardware addresses one machine sends Wake-on-LAN packets to. Nothing else can be asked for: the sender broadcasts
// on its own networks, so a command can never point it at another address.
struct UPDRAFT_FLEET_EXPORT Wake
{
    static constexpr std::size_t kMaxAddresses = 50;
    std::vector<std::string> macs; // "aa:bb:cc:dd:ee:ff"

    static bool validMac(std::string_view mac);      // lower case, one machine's: not a group address, not all zeros
    static bool validNetwork(std::string_view name); // the owner's name for a network: 1 to 40 letters, digits, . _ -
    static bool read(const base::Json& o, Wake* out, std::string* why);
    static base::Json toJson(const Wake& w);

    static bool refuse(std::string* why, const char* text);
    static int hexDigit(char c);
};

} // namespace updraft::fleet
