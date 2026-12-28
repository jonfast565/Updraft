#include "MacPrograms.h"

#include "MacFile.h"

#include <AppleEvents.h>

namespace updraft::macos9
{

using legacy::Program;

bool MacPrograms::ours(const ProcessSerialNumber& process)
{
    ProcessSerialNumber self = {};
    ProcessSerialNumber other = process;
    Boolean same = false;

    return GetCurrentProcess(&self) != noErr || SameProcess(&self, &other, &same) != noErr || same;
}

bool MacPrograms::next(ProcessSerialNumber* process, Program* out)
{
    constexpr OSType kFinder = 'MACS';

    if (GetNextProcess(process) != noErr)
    {
        return false;
    }

    *out = {};
    Str255 name = {};
    ProcessInfoRec info = {};
    info.processInfoLength = sizeof info;
    info.processName = name;

    if (GetProcessInformation(process, &info) != noErr)
    {
        return true;
    }

    if (info.processMode & modeOnlyBackground || info.processSignature == kFinder || ours(*process))
    {
        return true;
    }

    out->id = std::to_string(process->highLongOfPSN) + ":" + std::to_string(process->lowLongOfPSN) + ":" +
              std::to_string(info.processLaunchDate);
    out->name = MacFile::text(name);

    // APPD: an application of the Apple menu
    out->window = info.processType == 'APPL' || info.processType == 'APPD' ? "Application" : "Desk accessory";
    out->bytes = std::int64_t(info.processSize);
    out->asks = info.processMode & modeHighLevelEventAware;

    if (!out->asks)
    {
        out->fixed = "It takes no requests from others. Switch to it and quit it there.";
    }

    return true;
}

std::optional<std::vector<Program>> MacPrograms::list(const std::vector<std::string>&)
{
    std::vector<Program> out;

    ProcessSerialNumber process = { 0, kNoProcess };
    for (Program p; next(&process, &p);)
    {
        if (!p.id.empty())
        {
            out.push_back(p);
        }
    }

    return out;
}

short MacPrograms::askToQuit(ProcessSerialNumber process)
{
    constexpr AESendMode kMayAskToSave = 0x20 | 0x40; // kAECanInteract and kAECanSwitchLayer
    constexpr short kOwnNumber = -1;                  // kAutoGenerateReturnID
    AEDesc to = {};
    AppleEvent quit = {};
    AppleEvent answer = {};
    OSErr error = AECreateDesc(typeProcessSerialNumber, &process, sizeof process, &to);

    if (error != noErr)
    {
        return error;
    }

    error = AECreateAppleEvent(kCoreEventClass, kAEQuitApplication, &to, kOwnNumber, 0, &quit);
    AEDisposeDesc(&to);

    if (error != noErr)
    {
        return error;
    }

    error = AESend(&quit, &answer, kAENoReply | kMayAskToSave, 0, -1, nullptr, nullptr);
    AEDisposeDesc(&quit);
    return error;
}

std::string MacPrograms::end(const Program& program, bool)
{
    ProcessSerialNumber process = { 0, kNoProcess };
    for (Program p; next(&process, &p);)
    {
        if (p.id != program.id)
        {
            continue;
        }

        const short answer = askToQuit(process);

        return answer == noErr ? "" : "Mac OS could not ask it (error " + std::to_string(answer) + ").";
    }

    return "It has quit already.";
}

} // namespace updraft::macos9
