// +--------------------------------------------------------------------------------------------------+
// | File:        SoundHost.h                                                                         |
// | Description: What HostSound needs of the session it belongs to.                                  |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/desk/SoundLine.h"
#include "updraft/desk/Wire.h"

namespace updraft::desk
{

// What HostSound needs of the session it belongs to. Called on any thread.
class SoundHost
{
public:
    SoundHost() = default;
    virtual ~SoundHost() = default;
    SoundHost(const SoundHost&) = delete;
    SoundHost& operator=(const SoundHost&) = delete;

    virtual void send(const Wire::Any& m) = 0;
    virtual bool soundFits() const = 0;               // else it is left out: late sound is worse than none
    virtual void asksMicrophone(bool asking) = 0;     // put the question to the person there, or take it back
    virtual void sounds(SoundLine line, bool on) = 0; // at each change
};

} // namespace updraft::desk
