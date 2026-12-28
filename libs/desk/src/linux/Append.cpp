#include "Append.h"

#include "BusArg.h"

#include <poll.h>
#include <unistd.h>

namespace updraft::desk
{

void Append::operator()(const BusArg::Options& o) const
{
    DBusMessageIter dict;

    dbus_message_iter_open_container(it, DBUS_TYPE_ARRAY, "{sv}", &dict);

    for (const auto& [key, value] : o)
    {
        DBusMessageIter entry;
        DBusMessageIter variant;

        dbus_message_iter_open_container(&dict, DBUS_TYPE_DICT_ENTRY, nullptr, &entry);
        Append{ &entry }(key);

        static constexpr const char* kTypes[] = { "b", "i", "u", "s" };

        dbus_message_iter_open_container(&entry, DBUS_TYPE_VARIANT, kTypes[value.index()], &variant);
        std::visit(Append
        {
            &variant
        }, value);
        dbus_message_iter_close_container(&entry, &variant);
        dbus_message_iter_close_container(&dict, &entry);
    }

    dbus_message_iter_close_container(it, &dict);
}

} // namespace updraft::desk
