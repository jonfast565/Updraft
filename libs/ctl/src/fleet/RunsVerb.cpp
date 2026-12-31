#include "RunsVerb.h"

#include "updraft/base/Json.h"

#include <iostream>
#include <map>
#include <string>

int RunsVerb::run() const
{
    std::string why;
    std::string query = m_p.isSet("machine") ? m_p.values("machine").front() : std::string();
    const auto answer = m_admin.call("GET", "/admin/commands/" + m_p.value("command") + "/runs", {}, &why,
                                     query.empty() ? std::map<std::string, std::string>()
                                                   : std::map<std::string, std::string>{ { "machine", query } });

    if (!answer)
    {
        return fail(why);
    }

    if (m_p.isSet("json"))
    {
        std::cout << answer->dump() << "\n";
        return kOk;
    }

    std::cout << (*answer)["name"].asString() << "\n";

    if ((*answer)["runs"].size() == 0)
    {
        std::cout << "it has not run yet\n";
    }

    for (const updraft::base::Json& x : (*answer)["runs"].array())
    {
        std::cout << x["received"].asString() << "  " << x["machine"].asString() << "  " << x["outcome"].asString()
                  << (x["code"].asString().empty() ? "" : " (" + x["code"].asString() + ")") << "  "
                  << x["command"].asString() << "\n";
    }

    return kOk;
}
