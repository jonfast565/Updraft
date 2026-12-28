#include "EngineCommands.h"

#include "updraft/uds/Files.h"

namespace updraft::agent
{

EngineCommands::JobAnswer EngineCommands::uninstall(const fleet::Command& c)
{
    JobAnswer answer;

    const auto uninstall = [&](std::string*)
    {
        answer.refusal = m_e.uninstall(c.product, c.id, &answer.pending);
        return answer.refusal.empty();
    };

    asCommand(uninstall);
    return answer;
}

} // namespace updraft::agent
