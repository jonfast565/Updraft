#include "UdsRunRecordingHost.h"

#include "support/ListOps.h"

#include <cstdint>
#include <cstring>
#include <string>

using namespace updraft;

void UdsRunRecordingHost::stepProgress(std::int64_t d, std::int64_t t, const std::string& item)
{
    ::updraft::test::ListOps::append(steps,
    {
        Step
        {
        d,
        t,
        item
        }
    });
}
