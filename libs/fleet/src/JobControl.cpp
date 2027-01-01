#include "updraft/fleet/JobControl.h"

#include "JobOpName.h"

#include <cctype>

namespace updraft::fleet
{

namespace
{

const JobOpName kJobOps[] =
{
    {
        JobControl::Op::Stop,
        "stop"
    },
    {
        JobControl::Op::Pause,
        "pause"
    },
    {
        JobControl::Op::Resume,
        "resume"
    }
};

}

std::string JobControl::describe() const
{
    return opName(op) + " " + (operation > 0 ? "file operation " + std::to_string(operation) : command);
}

std::string JobControl::opName(Op op)
{
    for (const JobOpName& x : kJobOps)
    {
        if (x.op == op)
        {
            return x.name;
        }
    }

    return {};
}

std::optional<JobControl::Op> JobControl::opFromName(std::string_view name)
{
    for (const JobOpName& x : kJobOps)
    {
        if (name == x.name)
        {
            return x.op;
        }
    }

    return std::nullopt;
}

} // namespace updraft::fleet
