// +--------------------------------------------------------------------------------------------------+
// | File:        PictureHost.h                                                                       |
// | Description: What PictureSender needs of the session it sends for.                               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/desk/Wire.h"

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

    virtual bool live() const = 0;     // the viewer proved itself; asked with the session's lock held
    virtual bool linkFull() const = 0; // pictures wait here, not in the network
    virtual bool usable() = 0;         // the screen may be shown and controlled at this moment
    virtual void send(const Wire::Any& m) = 0;
    virtual void end(const std::string& reason) = 0;
};

} // namespace updraft::desk
