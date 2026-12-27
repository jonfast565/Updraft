#include "MacApplication.h"

#include "Forward.h"
#include "Hfs.h"
#include "MacFile.h"
#include "MacSystem.h"
#include "updraft/legacy/MacBinary.h"

#include <Processes.h>

namespace updraft::macos9
{

std::string MacApplication::unpack(const std::string& from, const FSSpec& where, bool applicationOnly)
{
    FSSpec source;
    FSSpec to = where;

    if (MacFile::spec(from, &source) != noErr)
    {
        return "The installer is gone";
    }

    Forward in(MacFile::open(source, MacFile::Fork::Data, false));
    std::string why;
    const auto file = legacy::MacBinary::parse(in.first(legacy::MacBinary::kHeader), MacFile::dataSize(source), &why);

    if (!file)
    {
        return why;
    }

    if (applicationOnly && file->type != 'APPL')
    {
        return "Not an application";
    }

    if (Hfs::create(to, file->creator, file->type) != noErr)
    {
        return "Cannot write the installer (is the disk full?)";
    }

    if (file->hasIcons)
    {
        constexpr unsigned short kHasBundle = 0x2000;
        FInfo info = {};
        if (Hfs::about(to, &info) == noErr)
        {
            info.fdFlags |= kHasBundle;
            Hfs::set(to, info);
        }
    }

    const bool data = in.part(file->dataAt, file->dataSize, MacFile::open(to, MacFile::Fork::Data, true).get());
    if (data && in.part(file->resourceAt, file->resourceSize, MacFile::open(to, MacFile::Fork::Resource, true).get()))
    {
        return {};
    }

    Hfs::remove(to);
    return "Cannot write the installer (is the disk full?)";
}

legacy::RunResult MacApplication::open(const legacy::RunRequest& request)
{
    legacy::RunResult result;
    FSSpec spec;
    const OSErr there = MacFile::spec(request.folder + ":Installer", &spec);

    if (there == noErr && Hfs::remove(spec) != noErr)
    {
        result.error = "The last installer is still open";
        return result;
    }

    if (there != noErr && there != fnfErr)
    {
        result.error = "Cannot open " + request.folder;
        return result;
    }

    result.error = unpack(request.file, spec, true);

    if (!result.error.empty())
    {
        return result;
    }

    return start(spec);
}

legacy::RunResult MacApplication::start(FSSpec spec)
{
    legacy::RunResult result;

    if (MacSystem::before7())
    {
        result.error = "System 6 cannot open an application for Updraft: publish it as an archive (.sit)";
        return result;
    }

    constexpr LaunchFlags kNoFileFlags = 0x0800; // use the application's own
    LaunchParamBlockRec launch = {};
    launch.launchBlockID = extendedBlock;
    launch.launchEPBLength = extendedBlockLen;
    launch.launchControlFlags = launchContinue | kNoFileFlags;
    launch.launchAppSpec = &spec;

    const OSErr error = LaunchApplication(&launch);
    if (error == noErr)
    {
        result.end = legacy::RunResult::End::Unknown;
    }
    else
    {
        result.error = error == memFullErr ? "Not enough memory: quit other applications"
                                           : "Mac OS could not open it (error " + std::to_string(error) + ")";
    }

    return result;
}

} // namespace updraft::macos9
