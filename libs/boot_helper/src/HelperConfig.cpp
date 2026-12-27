#include "updraft/boot_helper/HelperConfig.h"

#include "updraft/base/Fs.h"
#include "updraft/base/TrustedPath.h"
#include "updraft/ipc/Client.h"

#include <algorithm>

namespace updraft::boot_helper
{

using base::Json;
using boot_net::BootNetwork;

namespace
{

bool refuse(std::string* why, const std::string& msg)
{
    if (why)
    {
        *why = msg;
    }

    return false;
}

bool onlyKeys(const Json& o, const std::vector<std::string>& known, std::string* why)
{
    for (const auto& entry : o.object())
    {
        if (std::find(known.begin(), known.end(), entry.first) == known.end())
        {
            return refuse(why, "unknown key " + entry.first);
        }
    }

    return true;
}

} // namespace

HelperPlaces HelperPlaces::ofSystem()
{
    HelperPlaces p;
#ifdef __APPLE__
    p.folder = "/Library/Application Support/Updraft Boot Helper";
    p.work = "/var/db/updraft-boot-helper";
    p.serviceFile = "/Library/LaunchDaemons/com.updraft.boot-helper.plist";
    p.logFile = "/var/log/updraft-boot-helper.log";
#else
    p.folder = "/opt/updraft-boot-helper";
    p.work = "/var/lib/updraft-boot-helper";
    p.serviceFile = "/etc/systemd/system/updraft-boot-helper.service";
#endif
    p.socket = ipc::Client::bootHelperName();
    return p;
}

bool HelperPlaces::changeable(const std::string& path) const
{
    return !(safe ? safe(path) : base::TrustedPath::onlyAdministratorsChange(path));
}

bool HelperConfig::read(const Json& o, HelperConfig* out, std::string* why)
{
    if (!o.isObject() || !onlyKeys(o, { "uid", "user", "network" }, why))
    {
        return o.isObject() ? false : refuse(why, "it is no object");
    }

    HelperConfig c;
    c.uid = o["uid"].isNumber() ? o["uid"].integer().value_or(-1) : -1;

    if (c.uid <= 0)
    {
        return refuse(why, "uid must be the number of a user's account, not root's");
    }

    if (!o["user"].isString() || o["user"].asString().empty())
    {
        return refuse(why, "user must be the account's name");
    }

    c.user = o["user"].asString();

    if (!o["network"].isObject() || !onlyKeys(o["network"], BootNetwork::keys(), why))
    {
        return o["network"].isObject() ? false : refuse(why, "network must be an object");
    }

    if (!BootNetwork::read(o["network"], "network.", &c.network, why))
    {
        return false;
    }

    if (c.network.dhcp == BootNetwork::Dhcp::None)
    {
        return refuse(why, "network.dhcp must be dnsmasq or proxy: without them there is nothing to do as root");
    }

    *out = std::move(c);
    return true;
}

Json HelperConfig::toJson() const
{
    Json o = Json::Object();
    return o.set("uid", uid).set("user", user).set("network", network.toJson());
}

std::optional<HelperConfig> HelperConfig::load(const HelperPlaces& places, std::string* why)
{
    const auto fail = [&](const std::string& m)
    {
        if (why)
        {
            *why = m;
        }

        return std::nullopt;
    };

    const std::string path = places.config();

    if (!base::Fs::existsAny(path))
    {
        return fail("the boot helper is not installed");
    }

    if (places.changeable(path))
    {
        return fail(path + " can be changed by people who are no administrators");
    }

    std::string err;
    const auto text = base::Fs::readRegular(path, 256 * 1024, &err);

    if (!text)
    {
        return fail(err);
    }

    const auto o = base::Json::parse(*text);
    HelperConfig c;

    if (!o)
    {
        return fail(path + " is no JSON");
    }

    if (!read(*o, &c, &err))
    {
        return fail(path + ": " + err);
    }

    return c;
}

} // namespace updraft::boot_helper
