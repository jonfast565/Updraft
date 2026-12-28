#include "FakeMachine.h"

#include "updraft/manage/AtStart.h"
#include "updraft/manage/Service.h"
#include "updraft/manage/ServiceOp.h"

using namespace updraft;

std::string FakeMachine::act(manage::ServiceOp op, const std::string& name)
{
    static const char* const words[] = { "start", "stop", "restart", "enable", "disable" };

    told.push_back(std::string(words[int(op)]) + " " + name);

    if (!trouble.empty())
    {
        return trouble;
    }

    for (manage::Service& s : all)
    {
        if (s.name != name)
        {
            continue;
        }

        if (op == manage::ServiceOp::Enable || op == manage::ServiceOp::Disable)
        {
            s.atStart = op == manage::ServiceOp::Enable ? manage::AtStart::On : manage::AtStart::Off;
        }
        else
        {
            s.state = op == manage::ServiceOp::Stop ? manage::ServiceState::Stopped : manage::ServiceState::Running;
        }
    }

    return {};
}
