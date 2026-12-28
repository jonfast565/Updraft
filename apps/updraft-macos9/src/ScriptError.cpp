#include "ScriptError.h"

#include "AppleScript.h"

#include <algorithm>
#include <AppleEvents.h>
#include <Events.h>
#include <cstddef>

namespace updraft::macos9
{

std::size_t ScriptError::read(AppleScript& as, OSType what, DescType type, void* to, std::size_t max)
{
    AEDesc desc = { typeNull, nullptr };

    if (as.scriptError(as.instance(), what, type, &desc) != noErr || !desc.dataHandle)
    {
        return 0;
    }

    const std::size_t n = std::min<std::size_t>(std::size_t(GetHandleSize(desc.dataHandle)), max);

    BlockMoveData(*desc.dataHandle, to, long(n));
    AEDisposeDesc(&desc);
    return n;
}

} // namespace updraft::macos9
