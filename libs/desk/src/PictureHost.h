// +--------------------------------------------------------------------------------------------------+
// | File:        PictureHost.h                                                                       |
// | Description: What PictureSender needs of the session it sends for.                               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/desk/Wire.h"

#include <cstddef>
#include <string>

namespace updraft::desk
{

// What PictureSender needs of the session it sends for.
class PictureHost
{
public:
    PictureHost() = default;
    virtual ~PictureHost() = default;
    PictureHost(const PictureHost&) = delete;
    PictureHost& operator=(const PictureHost&) = delete;

    virtual bool live() const = 0;         // the viewer proved itself; asked with the session's lock held
    virtual bool linkFull() const = 0;     // pictures wait here, not in the network
    virtual std::size_t piece() const = 0; // of a picture's data in one message
    virtual bool waitForRoom() = 0;        // between two pieces; false when the session is over
    virtual bool usable() = 0;             // the screen may be shown and controlled at this moment
    virtual void send(const Wire::Any& m) = 0;
    virtual void end(const std::string& reason) = 0;
};

} // namespace updraft::desk
