// +--------------------------------------------------------------------------------------------------+
// | File:        MacHold.h                                                                           |
// | Description: The person's own mouse and keyboard on a Mac, kept from everything while somebody   |
// |              else controls it: an event tap below the session, where what Updraft posts doesn't  |
// |              come by. macOS removes it with this process.                                        |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/desk/LocalHold.h"
#include "updraft/desk/LocalInput.h"

#include <functional>
#include <memory>
#include <ApplicationServices/ApplicationServices.h>

namespace updraft::desk
{

// The person's own mouse and keyboard on a Mac, kept from everything while somebody else controls it: an event tap
// below the session, where what Updraft posts doesn't come by. macOS removes it with this process. It needs the same
// permission as controlling does.
class MacHold
{
public:
    explicit MacHold(std::function<void()> out); // the way out was used; from a thread of its own
    ~MacHold();
    MacHold(const MacHold&) = delete;
    MacHold& operator=(const MacHold&) = delete;
    LocalInput hold(bool on);

private:
    struct Tap;
    std::unique_ptr<Tap> m_tap;
    std::function<void()> m_out;
};

} // namespace updraft::desk
