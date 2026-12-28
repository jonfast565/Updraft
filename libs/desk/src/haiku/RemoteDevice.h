// +--------------------------------------------------------------------------------------------------+
// | File:        RemoteDevice.h                                                                      |
// | Description: The device in the input_server.                                                     |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "InputPost.h"

#include <Application.h>
#include <Bitmap.h>
#include <File.h>
#include <InterfaceDefs.h>
#include <Message.h>
#include <Roster.h>
#include <Screen.h>
#include <View.h>
#include <cstring>
#include <string>

namespace updraft::desk
{

// The device in the input_server. Its file comes with this program; Haiku loads it as soon as it lies in the person's
// own add-ons.
class RemoteDevice
{
public:
    static bool ready(std::string* why);

    static bool send(InputPost p)
    {
        const port_id to = port();

        p.owner = ::getpid();
        return to >= 0 && write_port_etc(to, InputPost::kCode, &p, sizeof p, B_RELATIVE_TIMEOUT, 200000) == B_OK;
    }

private:
    // Only the input_server's: any program may make a port of that name.
    static port_id port();
};

} // namespace updraft::desk
