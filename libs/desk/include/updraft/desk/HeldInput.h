// +--------------------------------------------------------------------------------------------------+
// | File:        HeldInput.h                                                                         |
// | Description: Remembers what is held down, so every backend releases it the same way.             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/desk/InputEvent.h"

#include <functional>
#include <vector>

namespace updraft::desk
{

// Remembers what is held down, so every backend releases it the same way.
class UPDRAFT_DESK_EXPORT HeldInput
{
public:
    void note(const InputEvent& e);
    std::vector<InputEvent> takeReleases(); // key and button releases, the last pressed first
    // Releases each through `send`, the last pressed first. One the system did not take stays held, for the next try.
    void release(const std::function<bool(const InputEvent&)>& send);

    bool empty() const { return m_held.empty(); }

private:
    std::vector<InputEvent> m_held;
};

} // namespace updraft::desk
