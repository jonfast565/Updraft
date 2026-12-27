#include "updraft/manage/Words.h"

#include "updraft/manage/ServiceOp.h"

#include <cstddef>

namespace updraft::manage
{

const char* Words::of(ServiceOp op)
{
    static constexpr const char* kAll[] =
    {
        "Start", "Stop", "Restart", "Start with the system:", "No longer start with the system:"
    };

    return kAll[std::size_t(op)];
}

} // namespace updraft::manage
