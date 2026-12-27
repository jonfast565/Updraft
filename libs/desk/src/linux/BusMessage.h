// +--------------------------------------------------------------------------------------------------+
// | File:        BusMessage.h                                                                        |
// | Description: A message's arguments as JSON (variants unwrapped, a dictionary with text keys as   |
// |              an object, a file descriptor as its place in `fds`), so what reads portal replies   |
// |              needs no D-Bus.                                                                     |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "Fd.h"
#include "updraft/base/Json.h"

#include <dbus/dbus.h>
#include <vector>

namespace updraft::desk
{

// A message's arguments as JSON (variants unwrapped, a dictionary with text keys as an object, a file descriptor as
// its place in `fds`), so what reads portal replies needs no D-Bus.
struct BusMessage
{
    base::Json args = base::Json::Array{};
    std::vector<Fd> fds;
    static BusMessage read(DBusMessage* m);
};

} // namespace updraft::desk
