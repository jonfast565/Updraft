#include "BusMetered.h"

#include <systemd/sd-bus.h>

namespace updraft::io
{

Metered::State BusMetered::state()
{
    sd_bus* bus = nullptr;

    if (sd_bus_open_system(&bus) < 0)
    {
        return Metered::State::Unknown;
    }

    sd_bus_error err = SD_BUS_ERROR_NULL;
    uint32_t v = 0;
    const int result =
        sd_bus_get_property_trivial(bus, "org.freedesktop.NetworkManager", "/org/freedesktop/NetworkManager",
                                    "org.freedesktop.NetworkManager", "Metered", &err, 'u', &v);

    sd_bus_error_free(&err);
    sd_bus_unref(bus);
    return result < 0 ? Metered::State::Unknown : Metered::fromNetworkManager(v);
}

} // namespace updraft::io
