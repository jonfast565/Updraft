// +--------------------------------------------------------------------------------------------------+
// | File:        Append.h                                                                            |
// | Description: Linux: appends one argument of the right type to a D-Bus message.                   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "BusArg.h"

#include <poll.h>
#include <unistd.h>

namespace updraft::desk
{

struct Append
{
    DBusMessageIter* it;

    void text(int type, const std::string& s) const
    {
        const char* p = s.c_str();

        dbus_message_iter_append_basic(it, type, &p);
    }

    void operator()(const std::string& s) const { text(DBUS_TYPE_STRING, s); }

    void operator()(const BusArg::Path& p) const { text(DBUS_TYPE_OBJECT_PATH, p.value); }

    void operator()(std::int32_t v) const { dbus_message_iter_append_basic(it, DBUS_TYPE_INT32, &v); }

    void operator()(std::uint32_t v) const { dbus_message_iter_append_basic(it, DBUS_TYPE_UINT32, &v); }

    void operator()(double v) const { dbus_message_iter_append_basic(it, DBUS_TYPE_DOUBLE, &v); }

    void operator()(bool v) const
    {
        const dbus_bool_t b = v;

        dbus_message_iter_append_basic(it, DBUS_TYPE_BOOLEAN, &b);
    }

    void operator()(const BusArg::Options& o) const;
};

} // namespace updraft::desk
