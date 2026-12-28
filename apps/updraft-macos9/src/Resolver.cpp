#include "Resolver.h"

#include "MacSystem.h"
#include "MacTcp.h"
#include "Mixed.h"

#include <cstring>
#include <Devices.h>
#include <Files.h>
#include <Memory.h>
#include <Resources.h>

namespace updraft::macos9
{

Resolver::Resolver()
{
    if (!load(kControlPanelFolderType, 'ztcp') && !load(kSystemFolderType, 'mtcp') &&
        !load(kControlPanelFolderType, 'mtcp'))
    {
        return;
    }

    m_open = short(call(kOpen, 1L, 0L)) == noErr;
}

Resolver::~Resolver()
{
    if (m_open)
    {
        call(kClose, 2L); // gives up what is still being looked up
    }

    if (m_code)
    {
        DisposeHandle(m_code);
    }
}

std::optional<std::uint32_t> Resolver::find(const std::string& name, int patience, const MacTcp::Idle& idle)
{
    static const UniversalProcPtr done = Mixed::routine(&found, kFound);

    if (!m_open || !done)
    {
        return std::nullopt;
    }

    std::string text = name;
    const long now = call(kFind, 3L, text.data(), &m_answer, done, &m_answered);

    const auto limit = TickCount() + patience * 60;
    bool on = true;
    while (on && short(now) == cacheFault && !m_answered && TickCount() < limit)
    {
        on = idle();
    }

    const bool ok = short(now) == noErr || (short(now) == cacheFault && m_answered && m_answer.result == noErr);

    return ok && m_answer.addresses[0] ? std::optional<std::uint32_t>(m_answer.addresses[0]) : std::nullopt;
}

bool Resolver::load(OSType folder, OSType creator)
{
    short volume;
    long directory;

    if (!MacSystem::folder(folder, &volume, &directory))
    {
        return false;
    }

    Str255 name;
    for (short i = 1; i < 2000; ++i)
    {
        CInfoPBRec record;

        std::memset(&record, 0, sizeof record);
        record.hFileInfo.ioNamePtr = name;
        record.hFileInfo.ioVRefNum = volume;
        record.hFileInfo.ioDirID = directory;
        record.hFileInfo.ioFDirIndex = i;

        if (PBGetCatInfoSync(&record) != noErr)
        {
            return false;
        }

        constexpr int kIsFolder = 16;
        if (record.hFileInfo.ioFlAttrib & kIsFolder || record.hFileInfo.ioFlFndrInfo.fdType != 'cdev' ||
            record.hFileInfo.ioFlFndrInfo.fdCreator != creator)
        {
            continue;
        }

        if (take(volume, directory, name))
        {
            return true;
        }
    }

    return false;
}

bool Resolver::take(short volume, long directory, const unsigned char* name)
{
    const short before = CurResFile();
    const short file = HOpenResFile(volume, directory, name, fsRdPerm);

    if (file == -1)
    {
        return false;
    }

    m_code = Get1IndResource('dnrp', 1);

    if (m_code)
    {
        DetachResource(m_code);
        MoveHHi(m_code);
        HLock(m_code);
    }

    CloseResFile(file);
    UseResFile(before);
    return m_code != nullptr;
}

} // namespace updraft::macos9
