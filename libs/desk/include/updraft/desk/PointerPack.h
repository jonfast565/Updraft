// +--------------------------------------------------------------------------------------------------+
// | File:        PointerPack.h                                                                       |
// | Description: A pointer's picture on its way to the viewer.                                       |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/desk/Messages.h"
#include "updraft/desk/Pointer.h"
#include "updraft/desk/PointerShape.h"

#include <memory>
#include <optional>

namespace updraft::desk
{

// A pointer's picture on its way to the viewer.
class UPDRAFT_DESK_EXPORT PointerPack
{
public:
    static std::optional<Messages::PointerLook> pack(const Pointer::Look& look);      // nothing: it can't be read
    static std::shared_ptr<const Pointer::Look> open(const Messages::PointerLook& m); // null: damaged
    // What a backend has. Pixels that invert the screen become black with a light edge, seen on any ground.
    static std::shared_ptr<const Pointer::Look> look(const PointerShape& s, int hotX, int hotY);

private:
    static bool inverts(const PointerShape& s, int x, int y); // false outside of it
    static std::uint32_t colourAt(const PointerShape& s, int x, int y);
};

} // namespace updraft::desk
