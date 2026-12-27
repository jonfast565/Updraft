// +--------------------------------------------------------------------------------------------------+
// | File:        Hello.h                                                                             |
// | Description: The first message of a session, from the machine: its one-time key, its own key,    |
// |              and the signature that ties both to this session (fleet::MachineKey::transcript).   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/sealed/Export.h"

#include <string>

namespace updraft::sealed
{

// The first message of a session, from the machine: its one-time key, its own key, and the signature that ties both to
// this session (fleet::MachineKey::transcript).
struct Hello
{
    std::string hostKey;
    std::string machineKey;
    std::string signature;
};

} // namespace updraft::sealed
