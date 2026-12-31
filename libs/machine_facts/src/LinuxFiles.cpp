#include "updraft/machine_facts/LinuxFiles.h"

namespace updraft::agent
{

using base::Json;

Json LinuxFiles::read(const std::vector<std::string>& files, const std::vector<std::string>& units,
                      std::string* why) const
{
    Json texts = Json::Object{};
    Json on = Json::Object{};

    for (const std::string& f : files)
    {
        texts.set(f, m_host.text(f, why));
    }

    for (const std::string& u : units)
    {
        on.set(u, m_host.unitOn(u));
    }

    return Json().set("files", std::move(texts)).set("units", std::move(on));
}

SystemPart::Done LinuxFiles::write(const std::map<std::string, std::string>& files,
                                   const std::vector<std::string>& units) const
{
    for (const auto& [path, text] : files)
    {
        if (const std::string why = m_host.write(path, text); !why.empty())
        {
            return { false, why };
        }
    }

    if (const std::string why = settled(); !why.empty())
    {
        return { false, why };
    }

    for (const std::string& u : units)
    {
        if (m_host.unitOn(u))
        {
            continue;
        }

        if (const std::string why = m_host.setUnit(u, true); !why.empty())
        {
            return { false, why };
        }
    }

    return {};
}

SystemPart::Done LinuxFiles::restore(const SystemItem&, const Json& before)
{
    for (const auto& [path, text] : before["files"].object())
    {
        if (const std::string why = m_host.write(path, text); !why.empty())
        {
            return { false, why };
        }
    }

    if (const std::string why = settled(); !why.empty())
    {
        return { false, why };
    }

    for (const auto& [unit, on] : before["units"].object())
    {
        if (m_host.unitOn(unit) == on.asBool())
        {
            continue;
        }

        if (const std::string why = m_host.setUnit(unit, on.asBool()); !why.empty())
        {
            return { false, why };
        }
    }

    return {};
}

} // namespace updraft::agent
