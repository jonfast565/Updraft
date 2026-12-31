#include "updraft/machine_care/PreferencePart.h"

#include "updraft/machine_facts/MacPreferences.h"

#include <set>

namespace updraft::agent
{

using base::Json;
using Is = SystemState::Is;

Json PreferencePart::wanted(const SystemItem& i)
{
    if (i.type == "yesno")
    {
        return Json().set("type", "boolean").set("value", i.text == "yes" ? "1" : "0");
    }

    return Json().set("type", i.type == "number" ? "integer" : "string").set("value", i.text);
}

SystemPart::Seen PreferencePart::look(const SystemItem& i)
{
    const MacPreferences all(m_host);
    const auto [read, now] = all.get(i.path, i.key);

    if (!read)
    {
        return { { Is::Unknown, "failed" }, {} };
    }

    if (all.managed(i.path, i.key))
    {
        return { { Is::Elsewhere, "managed" }, now };
    }

    if (now == wanted(i))
    {
        return { { Is::InPlace, "" }, now };
    }

    static const std::set<std::string, std::less<>> plain{ "string", "integer", "float", "boolean" };
    if (!now.isNull() && !plain.contains(now["type"].asString()))
    {
        return { { Is::Impossible, "other-kind" }, now }; // a list or a date could not be put back
    }

    return { { Is::Differs, "" }, now };
}

SystemPart::Done PreferencePart::apply(const SystemItem& i, const Json&)
{
    return restore(i, wanted(i));
}

SystemPart::Done PreferencePart::restore(const SystemItem& i, const Json& before)
{
    const std::string why = MacPreferences(m_host).set(i.path, i.key, before);

    return { why.empty(), why };
}

} // namespace updraft::agent
