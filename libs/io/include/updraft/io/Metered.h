// +--------------------------------------------------------------------------------------------------+
// | File:        Metered.h                                                                           |
// | Description: Whether the connection the machine uses now costs per byte, from the operating      |
// |              system: macOS Network.framework's current path: "expensive" (cellular, a phone's    |
// |              hotspot) or "constrained" (Low Data Mode).                                          |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/io/Export.h"

namespace updraft::io
{

// Whether the connection the machine uses now costs per byte, from the operating system:
//   macOS    Network.framework's current path: "expensive" (cellular, a phone's hotspot) or "constrained" (Low Data
//            Mode). Qt's macOS backend never reported this, so defer_on_metered had no effect there before.
//   Windows  (untested) the Network List Manager's cost for the internet connection: Fixed or Variable, as Qt reads it.
//   Linux    (untested) NetworkManager's Metered property over D-Bus (yes or guess-yes, as Qt reads it), when the
//            build found libsystemd; otherwise Unknown.
// Unknown is reported as such; now() treats it as not metered, so a machine whose OS cannot tell still updates.
class UPDRAFT_IO_EXPORT Metered
{
public:
    enum class State
    {
        Unknown,
        Metered,
        NotMetered
    };

    static State state();

    static bool now() { return state() == State::Metered; }

    // The platforms' answers, mapped the way Qt maps them (tested everywhere).
    static State fromApplePath(bool expensive, bool constrained);
    static State fromWindowsCost(unsigned long nlmCostFlags); // NLM_CONNECTION_COST_*
    static State fromNetworkManager(unsigned nmMetered); // NMMetered: 0 unknown, 1 yes, 2 no, 3 guess-yes, 4 guess-no
};

} // namespace updraft::io
