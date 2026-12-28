#include "BusMessage.h"

#include "Fd.h"

#include <poll.h>
#include <unistd.h>

namespace updraft::desk
{

using base::Json;

namespace
{

Json valueAt(DBusMessageIter* it, std::vector<Fd>* fds);

template <class T>
T basic(DBusMessageIter* it)
{
    T v{};

    dbus_message_iter_get_basic(it, &v);
    return v;
}

// An array: a dictionary with text keys becomes an object, anything else a list.
Json arrayAt(DBusMessageIter* it, std::vector<Fd>* fds)
{
    const bool dict = dbus_message_iter_get_element_type(it) == DBUS_TYPE_DICT_ENTRY;
    Json out = dict ? Json(Json::Object{}) : Json(Json::Array{});

    DBusMessageIter iter;
    for (dbus_message_iter_recurse(it, &iter); dbus_message_iter_get_arg_type(&iter) != DBUS_TYPE_INVALID;
         dbus_message_iter_next(&iter))
    {
        if (!dict)
        {
            out.push(valueAt(&iter, fds));
            continue;
        }

        DBusMessageIter pair;

        dbus_message_iter_recurse(&iter, &pair);

        const Json key = valueAt(&pair, fds);

        dbus_message_iter_next(&pair);

        if (key.isString())
        {
            out.set(key.asString(), valueAt(&pair, fds));
        }
    }

    return out;
}

Json structAt(DBusMessageIter* it, std::vector<Fd>* fds)
{
    Json out = Json::Array{};

    DBusMessageIter iter;
    for (dbus_message_iter_recurse(it, &iter); dbus_message_iter_get_arg_type(&iter) != DBUS_TYPE_INVALID;
         dbus_message_iter_next(&iter))
    {
        out.push(valueAt(&iter, fds));
    }

    return out;
}

Json valueAt(DBusMessageIter* it, std::vector<Fd>* fds)
{
    switch (dbus_message_iter_get_arg_type(it))
    {
    case DBUS_TYPE_BOOLEAN:
        return basic<dbus_bool_t>(it) != 0;
    case DBUS_TYPE_BYTE:
        return int(basic<unsigned char>(it));
    case DBUS_TYPE_INT16:
        return int(basic<dbus_int16_t>(it));
    case DBUS_TYPE_UINT16:
        return int(basic<dbus_uint16_t>(it));
    case DBUS_TYPE_INT32:
        return int(basic<dbus_int32_t>(it));
    case DBUS_TYPE_UINT32:
        return double(basic<dbus_uint32_t>(it));
    case DBUS_TYPE_INT64:
        return double(basic<dbus_int64_t>(it));
    case DBUS_TYPE_UINT64:
        return double(basic<dbus_uint64_t>(it));
    case DBUS_TYPE_DOUBLE:
        return basic<double>(it);
    case DBUS_TYPE_STRING:
    case DBUS_TYPE_OBJECT_PATH:
    case DBUS_TYPE_SIGNATURE:
        return std::string(basic<const char*>(it));
    case DBUS_TYPE_UNIX_FD:
        fds->emplace_back(basic<int>(it));
        return int(fds->size()) - 1;
    case DBUS_TYPE_ARRAY:
        return arrayAt(it, fds);
    case DBUS_TYPE_VARIANT:
    {
        DBusMessageIter inner;

        dbus_message_iter_recurse(it, &inner);
        return valueAt(&inner, fds);
    }
    case DBUS_TYPE_STRUCT:
        return structAt(it, fds);
    default:
        return {};
    }
}

}

BusMessage BusMessage::read(DBusMessage* m)
{
    BusMessage out;
    DBusMessageIter it;

    if (!dbus_message_iter_init(m, &it))
    {
        return out;
    }

    do
    {
        out.args.push(valueAt(&it, &out.fds));
    } while (dbus_message_iter_next(&it));

    return out;
}

} // namespace updraft::desk
