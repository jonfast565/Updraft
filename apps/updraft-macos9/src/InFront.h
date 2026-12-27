// +--------------------------------------------------------------------------------------------------+
// | File:        InFront.h                                                                           |
// | Description: Updraft in front of all other programs while this lives, then the one that was.     |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <Events.h>
#include <Processes.h>

#include <functional>

namespace updraft::macos9
{

// Updraft in front of all other programs while this lives, then the one that was. System 6 has no way to ask for that.
class InFront
{
public:
    explicit InFront(const std::function<void(EventRecord&)>& onEvent);
    ~InFront();
    InFront(const InFront&) = delete;
    InFront& operator=(const InFront&) = delete;

private:
    static bool ours();
    ProcessSerialNumber m_before = {};
    bool m_moved = false;
};

} // namespace updraft::macos9
