#include "updraft/machine_care/SystemServices.h"

#include "updraft/base/Text.h"
#include "updraft/machine_facts/SystemRecordFile.h"

#include <algorithm>

namespace updraft::agent
{

using base::Text;
using manage::AtStart;
using manage::Service;
using manage::ServiceOp;

SystemServices::Found SystemServices::find(const std::string& name)
{
    if (!m_machine)
    {
        return { "unsupported", {} };
    }

    if (!m_all)
    {
        m_all = m_machine->services();
    }

    if (!m_all->reason.empty())
    {
        return { m_all->reason, {} };
    }

    const std::string low = Text::lowerUnicode(name);

    const auto is = [&](const Service& s)
    {
        return s.name == name || s.name == name + ".service" ||
               (SystemRecordFile::here() == "windows" && Text::lowerUnicode(s.name) == low);
    };

    const auto it = std::ranges::find_if(m_all->items, is);

    return { "", it == m_all->items.end() ? std::nullopt : std::optional(*it) };
}

std::string SystemServices::act(ServiceOp op, const std::string& name)
{
    const Found found = find(name);

    if (!found.trouble.empty())
    {
        return found.trouble;
    }

    if (!found.service)
    {
        return "no-service";
    }

    if (!found.service->fixed.empty())
    {
        return found.service->fixed;
    }

    m_all.reset();
    return m_machine->act(op, found.service->name);
}

std::string SystemServices::forbid(const std::string& name)
{
    const Found found = find(name);

    if (!found.service)
    {
        return found.trouble.empty() ? "no-service" : found.trouble;
    }

    if (!found.service->fixed.empty())
    {
        return found.service->fixed;
    }

    m_all.reset();
    return m_machine->forbid(found.service->name);
}

std::string SystemServices::bring(const std::string& name, bool wanted, AtStart start)
{
    const Found found = find(name);

    if (!found.service)
    {
        return found.trouble.empty() ? "no-service" : found.trouble;
    }

    // First whether it starts with the system: one that is kept running by the system would come back after a stop.
    if (start != found.service->atStart && found.service->atStart != AtStart::Fixed &&
        (start == AtStart::On || start == AtStart::Off))
    {
        if (const std::string why = act(start == AtStart::On ? ServiceOp::Enable : ServiceOp::Disable, name);
            !why.empty())
        {
            return why;
        }
    }

    const Found now = find(name);

    if (!now.service)
    {
        return now.trouble.empty() ? "no-service" : now.trouble;
    }

    return up(*now.service) == wanted ? "" : act(wanted ? ServiceOp::Start : ServiceOp::Stop, name);
}

} // namespace updraft::agent
