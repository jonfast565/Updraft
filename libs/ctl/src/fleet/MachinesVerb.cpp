#include "MachinesVerb.h"

#include "updraft/base/Json.h"
#include "updraft/base/Text.h"
#include "updraft/results/FleetCsv.h"

#include <iostream>
#include <string>
#include <vector>

int MachinesVerb::run() const
{
    std::string why;

    if (m_p.isSet("where") && m_p.isSet("tag"))
    {
        std::cerr << "error: give --where or --tag, not both\n";
        return kUsage;
    }

    const std::string where = condition();
    const bool search = m_p.isSet("where") || !where.empty();
    const auto currentFound = search ? found(where, &why) : m_admin.call("GET", "/admin/machines", {}, &why);

    if (!currentFound)
    {
        return fail(why);
    }

    if (m_p.isSet("json"))
    {
        printJson(*currentFound);
        return kOk;
    }

    const auto& ms = (*currentFound)["machines"].array();

    if (search)
    {
        std::cerr << summary(*currentFound) << "\n";
    }

    if (m_p.isSet("csv"))
    {
        std::cout << updraft::results::FleetCsv::machines((*currentFound)["machines"]);
        return kOk;
    }

    if (ms.empty())
    {
        std::cout << "no machines yet\n";
    }

    for (const updraft::base::Json& m : ms)
    {
        const updraft::base::Json& compliance = m["compliance"];
        std::vector<std::string> products;

        for (const updraft::base::Json& pv : m["products"].array())
        {
            products.push_back(pv["product"].asString() + ' ' + pv["installed"].asString());
        }

        const std::string& label = m["label"].asString();

        std::cout << m["id"].asString() << "  " << padded(m["presence"].asString(), 8) << "  "
                  << (label.empty() ? "-" : label) << "  [" << updraft::base::Text::join(products, ", ") << "]  pass "
                  << num(compliance["pass"]) << " fail " << num(compliance["fail"]) << " unknown "
                  << num(compliance["unknown"]) << tagsOf(m) << "\n";
    }

    return kOk;
}

std::string MachinesVerb::tagsOf(const updraft::base::Json& m)
{
    std::string out;

    for (const updraft::base::Json& t : m["tags"].array())
    {
        out += " #" + t.asString();
    }

    return out.empty() ? out : " " + out;
}
