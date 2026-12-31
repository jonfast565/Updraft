#include "ComplianceVerb.h"

#include "updraft/base/Json.h"
#include "updraft/results/FleetCsv.h"

#include <algorithm>
#include <iostream>
#include <string>

int ComplianceVerb::run() const
{
    std::string why;
    const auto answer = m_admin.call("GET", "/admin/compliance", {}, &why);

    if (!answer)
    {
        return fail(why);
    }

    if (m_p.isSet("json"))
    {
        printJson(*answer);
        return kOk;
    }

    const auto& rules = (*answer)["rules"].array();

    if (m_p.isSet("csv"))
    {
        return csv((*answer)["rules"]);
    }

    if (rules.empty())
    {
        std::cout << "no compliance rules (PUT /admin/rules, or add one in the console)\n";
        return kOk;
    }

    bool anyFail = false;

    for (const updraft::base::Json& o : rules)
    {
        std::cout << o["id"].asString() << ": pass " << num(o["pass"]) << ", fail " << num(o["fail"]) << ", unknown "
                  << num(o["unknown"]) << (o["excepted"].asInt() ? ", excepted " + num(o["excepted"]) : std::string())
                  << "   " << o["title"].asString() << "\n";

        for (const updraft::base::Json& f : o["failing"].array())
        {
            std::cout << "    " << f["machine"].asString() << "  " << f["evidence"].asString() << "\n";
            anyFail = true;
        }

        for (const updraft::base::Json& f : o["excepted_machines"].array())
        {
            std::cout << "    " << f["machine"].asString() << "  excepted until " << f["until"].asString() << ": "
                      << f["reason"].asString() << "\n";
        }
    }

    return m_p.isSet("fail-on-noncompliant") && anyFail ? kFail : kOk; // for scripts and CI
}

int ComplianceVerb::csv(const updraft::base::Json& rules) const
{
    std::cout << updraft::results::FleetCsv::compliance(rules);

    const auto matches = [](const updraft::base::Json& r)
    {
        return r["fail"].asInt() > 0;
    };

    const bool anyFail = std::any_of(rules.array().begin(), rules.array().end(), matches);

    return m_p.isSet("fail-on-noncompliant") && anyFail ? kFail : kOk;
}
