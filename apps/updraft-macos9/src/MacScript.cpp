#include "MacScript.h"

#include "AppleScript.h"
#include "Limit.h"
#include "Mixed.h"
#include "ScriptError.h"
#include "SharedLibrary.h"
#include "updraft/base/Text.h"

#include <AppleEvents.h>
#include <Events.h>

namespace updraft::macos9
{

namespace
{

using ScriptId = unsigned long;

constexpr long kForHumans = 0x00000008; // kOSAModeDisplayForHumans: a text without its quotation marks

}

std::string MacScript::shown(AppleScript& as, unsigned long value)
{
    AEDesc desc = { typeNull, nullptr };

    if (as.display(as.instance(), value, typeChar, kForHumans, &desc) != noErr || !desc.dataHandle)
    {
        return {};
    }

    const std::size_t n = std::min<std::size_t>(std::size_t(GetHandleSize(desc.dataHandle)), kMostShown);
    std::string text(n, ' ');

    BlockMoveData(*desc.dataHandle, text.data(), long(n));
    AEDisposeDesc(&desc);
    return base::Text::replaceAll(text, "\r", "\n");
}

legacy::RunResult MacScript::run(const std::string& text, int timeoutSeconds, const std::function<void()>& idle)
{
    legacy::RunResult result;
    AppleScript as;

    if (!as)
    {
        result.error = "AppleScript is not installed on this Mac";
        return result;
    }

    // AppleScript's lines end with a return
    const std::string source = base::Text::replaceAll(base::Text::replaceAll(text, "\r\n", "\r"), "\n", "\r");
    AEDesc desc;

    if (AECreateDesc(typeChar, source.data(), long(source.size()), &desc) != noErr)
    {
        result.error = "Not enough memory";
        return result;
    }

    ScriptId script = 0;
    ScriptId value = 0;
    const long compiled = as.compile(as.instance(), &desc, 0, &script);

    AEDisposeDesc(&desc);

    if (compiled != noErr)
    {
        result.error = "Not a script this Mac understands: " + ScriptError::message(as);
        return result;
    }

    Limit limit(as, timeoutSeconds, idle);
    const long ended = as.execute(as.instance(), script, 0, 0, &value);

    result.end = limit.passed() ? legacy::RunResult::End::TimedOut : legacy::RunResult::End::Exited;
    result.exitCode = int(ScriptError::number(as, ended));

    if (ended != noErr && !limit.passed())
    {
        result.error = ScriptError::message(as); // all there is to say: nothing is printed here
    }

    if (ended == noErr && value != 0)
    {
        result.said = shown(as, value);
    }

    return result;
}

} // namespace updraft::macos9
