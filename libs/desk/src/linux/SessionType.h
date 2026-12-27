// +--------------------------------------------------------------------------------------------------+
// | File:        SessionType.h                                                                       |
// | Description: Which display system this session runs on.                                          |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <functional>
#include <string>

namespace updraft::desk
{

// Which display system this session runs on. A Wayland session usually has an X server too (XWayland), which shows
// only some windows and cannot control the desktop, so Wayland is never taken for X11.
class SessionType
{
public:
    enum class Kind
    {
        None,
        X11,
        Wayland
    };
    using Env = std::function<std::string(const char*)>;
    static Kind of(const Env& env);
    static Kind current();
};

} // namespace updraft::desk
