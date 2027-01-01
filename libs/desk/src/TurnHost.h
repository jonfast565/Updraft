// +--------------------------------------------------------------------------------------------------+
// | File:        TurnHost.h                                                                          |
// | Description: What ControlTurn needs of the session it belongs to.                                |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/desk/InputEvent.h"
#include "updraft/desk/LocalInput.h"
#include "updraft/desk/Wire.h"

namespace updraft::desk
{

// What ControlTurn needs of the session it belongs to.
class TurnHost
{
public:
    TurnHost() = default;
    virtual ~TurnHost() = default;
    TurnHost(const TurnHost&) = delete;
    TurnHost& operator=(const TurnHost&) = delete;

    virtual bool usable() = 0;           // the screen may be shown and controlled at this moment
    virtual bool macroRuns() const = 0;  // it has the mouse and keyboard
    virtual bool macroWaits() const = 0; // for the person there, who needs their own to go on
    virtual void stopMacro() = 0;        // and waits until it is over
    virtual void send(const Wire::Any& m) = 0;
    virtual void answer(const Wire::Any& m) = 0;
    virtual void steers(double x, double y) = 0; // the viewer is about to put the pointer there
    virtual void done(const InputEvent& e) = 0;  // it reached the desktop
    virtual void held(LocalInput state) = 0;     // the person's own mouse and keyboard, at each change
    virtual void controlled(bool on) = 0;        // at each change
};

} // namespace updraft::desk
