#include "updraft/machine_care/RegistryPart.h"

#include "updraft/base/Text.h"

namespace updraft::agent
{

using base::Json;
using base::Text;
using Is = SystemState::Is;

SystemPart::Seen RegistryPart::look(const SystemItem& i)
{
    if (!m_host.registry)
    {
        return { { Is::Impossible, "not-here" }, {} };
    }

    const Json now = m_host.get(i.path, i.key);
    const bool is = !now.contains("none") && now["type"].asString() == i.type && now["data"].asString() == i.text;
    const bool policy = Text::lower(i.path).starts_with("software\\policies\\");

    return { { is ? Is::InPlace : Is::Differs, "" }, now, m_host.managed && policy && !now.contains("none") };
}

SystemPart::Done RegistryPart::apply(const SystemItem& i, const Json&)
{
    const std::string why = m_host.put(i.path, i.key, Json().set("type", i.type).set("data", i.text));

    return { why.empty(), why };
}

SystemPart::Done RegistryPart::restore(const SystemItem& i, const Json& before)
{
    const std::string why = m_host.registry ? m_host.put(i.path, i.key, before) : "not-here";

    return { why.empty(), why };
}

} // namespace updraft::agent
