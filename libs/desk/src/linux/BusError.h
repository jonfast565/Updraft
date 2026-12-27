// +--------------------------------------------------------------------------------------------------+
// | File:        BusError.h                                                                          |
// | Description: Linux: a D-Bus error that is freed when it goes out of scope.                       |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <dbus/dbus.h>
#include <poll.h>
#include <unistd.h>
#include <string>

namespace updraft::desk
{

struct BusError
{
    DBusError e;

    BusError() { dbus_error_init(&e); }

    ~BusError() { dbus_error_free(&e); }

    std::string text() const { return e.message ? e.message : "D-Bus error"; }
};

} // namespace updraft::desk
