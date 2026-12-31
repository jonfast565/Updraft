#include "InstallsVerb.h"

#include "updraft/base/Json.h"
#include "updraft/fleet/Removed.h"

#include <iostream>
#include <string>

int InstallsVerb::run() const
{
    const auto machines = m_p.values("machine");

    if (machines.size() != 1)
    {
        std::cerr << "error: installs needs one --machine ID\n";
        return kUsage;
    }

    std::string why;
    const auto list = m_admin.call("GET", "/admin/machines/" + machines[0] + "/installs", {}, &why);

    if (!list)
    {
        return fail(why);
    }

    if (m_p.isSet("json"))
    {
        printJson(*list);
        return kOk;
    }

    if ((*list)["installs"].array().empty())
    {
        std::cout << "no install logs from this machine (it needs report.install_logs)\n";
    }

    if (const auto kept = (*list)["kept_days"].asInt(); kept > 0)
    {
        std::cerr << "(entries older than " << updraft::fleet::Removed::days(kept) << " are removed)\n";
    }

    for (const updraft::base::Json& i : (*list)["installs"].array())
    {
        std::cout << i["started"].asString() << "  " << i["product"].asString() << " " << i["version"].asString()
                  << "  " << i["kind"].asString() << "  " << i["state"].asString() << "  " << i["log"].asString()
                  << "\n";
    }

    return kOk;
}
