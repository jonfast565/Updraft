// +--------------------------------------------------------------------------------------------------+
// | File:        PortalFacts.h                                                                       |
// | Description: What the running desktop's portal says it offers.                                   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/desk/Permissions.h"
#include "updraft/desk/Pointer.h"

#include <cstdint>

namespace updraft::desk
{

// What the running desktop's portal says it offers. Read at run time, never assumed from the desktop's name.
struct PortalFacts
{
    enum : std::uint32_t
    {
        Monitor = 1,
        Keyboard = 1,
        Pointer = 2,
        CursorEmbedded = 2
    };

    // ScreenCast; version 0 = there is none
    std::uint32_t castVersion = 0;
    std::uint32_t sources = 0;
    std::uint32_t cursors = 0;
    // RemoteDesktop
    std::uint32_t remoteVersion = 0;
    std::uint32_t devices = 0;
    Permissions permissions() const;

    bool eis() const { return remoteVersion >= 2; } // ConnectToEIS

    bool castTokens() const { return castVersion >= 4; }

    bool remoteTokens() const { return remoteVersion >= 2; }
};

} // namespace updraft::desk
