#include "updraft/machine_facts/WindowsValues.h"

namespace updraft::agent
{

using base::Json;

Json WindowsValues::read(const char* key, const std::vector<std::string>& names) const
{
    Json now = Json::Object{};

    for (const std::string& n : names)
    {
        now.set(n, m_host.get(key, n));
    }

    return now;
}

SystemPart::Done WindowsValues::put(const char* key, const std::map<std::string, std::int64_t>& values)
{
    for (const auto& [name, n] : values)
    {
        if (const std::string why = m_host.put(key, name, Json().set("type", "dword").set("data", std::to_string(n)));
            !why.empty())
        {
            return { false, why };
        }
    }

    return {};
}

SystemPart::Done WindowsValues::restore(const SystemItem&, const Json& before)
{
    for (const auto& [name, value] : before.object())
    {
        if (const std::string why = m_host.put(key(), name, value); !why.empty())
        {
            return { false, why };
        }
    }

    return {};
}

} // namespace updraft::agent
