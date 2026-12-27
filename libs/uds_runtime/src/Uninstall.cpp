#include "Prerequisites.h"
#include "Replayer.h"
#include "updraft/uds/Files.h"

namespace updraft::uds
{

void registerLogReplayer(const std::string& kind, LogReplayFn fn, bool deferred)
{
    Replayer::replayers()[kind] = { std::move(fn), deferred };
}

} // namespace updraft::uds
