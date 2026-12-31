#include "FleetVerb.h"

#include "fleet/FleetApi.h"
#include "SecondApproval.h"
#include "updraft/base/Json.h"
#include "updraft/fleet/Removed.h"
#include "updraft/rule_lang/MachineTags.h"

#include <iostream>
#include <optional>
#include <string>

int FleetVerb::fail(const std::string& why)
{
    std::cerr << "error: " << why << "\n";
    return kFail;
}

void FleetVerb::printJson(const updraft::base::Json& j)
{
    std::cout << j.dump(4) << "\n";
}

bool FleetVerb::saidRemoved(const updraft::base::Json& answer, const char* what)
{
    const auto gone = updraft::fleet::Removed::fromJson(answer["removed"]);

    if (gone)
    {
        std::cerr << "(" << what << gone->text() << ")\n";
    }

    return gone.has_value();
}

std::string FleetVerb::condition() const
{
    return m_p.isSet("where") ? m_p.value("where") : updraft::fleet::MachineTags::condition(m_p.values("tag"));
}

std::optional<updraft::base::Json> FleetVerb::found(const std::string& where, std::string* why) const
{
    return FleetApi::find(m_p.value("server"), FleetApi::tokenFor(m_p.value("server")), where, why);
}

std::string FleetVerb::summary(const updraft::base::Json& r)
{
    const auto size = r["machines"].size();
    const std::string unknown =
        r["undetermined"].asInt() > 0 ? ", " + num(r["undetermined"]) + " can't be judged" : std::string();

    return std::to_string(size) + (size == 1 ? " machine matches" : " machines match") + unknown;
}

SecondApproval::Call FleetVerb::admin() const
{
    return [this](const std::string& method, const std::string& path, const std::string& body, std::string* error)
    {
        return m_admin.call(method, path, body, error);
    };
}
