// +--------------------------------------------------------------------------------------------------+
// | File:        PortalStream.h                                                                      |
// | Description: One screen the person chose: its PipeWire node, and where it is in the desktop's    |
// |              own coordinates.                                                                    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <cstdint>
#include <string>
#include <utility>

namespace updraft::desk
{

// One screen the person chose: its PipeWire node, and where it is in the desktop's own coordinates.
struct PortalStream
{
    std::uint32_t node = 0;
    // width 0 = not said
    double x = 0;
    double y = 0;
    double width = 0;
    double height = 0;
    // its pictures' size, which scaling makes another; 0 = none came yet
    int pixelsWide = 0;
    int pixelsHigh = 0;
    std::string mapping; // names the same screen to libei
    // A position from 0..1 of the screen to the stream's coordinates; `pixels*` are used when the portal gave no size.
    std::pair<double, double> at(double px, double py, int pixelsWide, int pixelsHigh) const;
    // For the portal's own input calls GNOME counts in the picture's pixels, others in the desktop's units, as the
    // portal's description says. Nothing in the portal tells which, so this goes by XDG_CURRENT_DESKTOP
    // ("ubuntu:GNOME"). The portal refuses what lies outside the units, so on a scaled GNOME a part is out of reach,
    // but no click lands elsewhere.
    static bool notifyInPixels(const std::string& currentDesktop);
    PortalStream forNotify(const std::string& currentDesktop) const;
};

} // namespace updraft::desk
