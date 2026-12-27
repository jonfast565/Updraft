#include "EngineCommands.h"

#include "updraft/uds/Files.h"

namespace updraft::agent
{

EngineCommands::JobAnswer EngineCommands::uninstall(const fleet::Command& c)
{
    JobAnswer a;
    const auto uninstall = [&](std::string*)
    {
        a.refusal = m_e.uninstall(c.product, c.id, &a.pending);
        return a.refusal.empty();
    };

    asCommand(uninstall);
    return a;
}

} // namespace updraft::agent
