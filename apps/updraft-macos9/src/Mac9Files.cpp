#include "Mac9Files.h"

#include "Hfs.h"
#include "MacFile.h"
#include "MacFolder.h"
#include "MapLocation.h"

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <Events.h>
#include <Resources.h>

#ifdef __m68k__
extern "C" pascal void ReadLocation(MapLocation* where) M68K_INLINE(0x205F, 0x203C, 0x000C, 0x00E4, 0xA051);
#else
extern "C" pascal void ReadLocation(MapLocation* where);
#endif
namespace updraft::macos9
{

long Mac9Files::secondsFromGmt()
{
    MapLocation where = {};

    ReadLocation(&where);

    const long low = where.gmtDelta & 0xffffff; // the top byte is the summer time flag

    return low & 0x800000 ? low - 0x1000000 : low;
}

void Mac9Files::useLocalTime()
{
    const long east = secondsFromGmt();
    const long size = std::labs(east);
    char zone[24];

    std::snprintf(zone, sizeof zone, "MAC%c%ld:%02ld", east > 0 ? '-' : '+', size / 3600,
                  size / 60 % 60); // POSIX counts westwards
    setenv("TZ", zone, 1);
    tzset();
}

// The Mac's clock shows local time.
base::TimePoint Mac9Files::now() const
{
    return base::Time::now() - std::chrono::seconds(secondsFromGmt());
}

std::int64_t Mac9Files::uptimeMilliseconds() const
{
    return std::int64_t(TickCount()) * 1000 / 60;
}

bool Mac9Files::makeFolder(const std::string& path)
{
    return MacFile::makeFolder(path);
}

bool Mac9Files::remove(const std::string& path)
{
    return MacFile::remove(path);
}

// Another folder is left to the caller, who copies; but nobody can delete the application that runs, only move it.
bool Mac9Files::rename(const std::string& from, const std::string& to)
{
    return from == programPath() ? MacFile::carry(from, to) : MacFile::rename(from, to);
}

std::vector<legacy::Host::Listed> Mac9Files::list(const std::string& folder)
{
    return MacFile::list(folder);
}

std::string Mac9Files::realPath(const std::string& folder) const
{
    FSSpec spec;

    return MacFile::spec(folder, &spec) == noErr ? MacFile::pathOf(spec) : folder;
}

std::unique_ptr<legacy::Stream> Mac9Files::open(const std::string& path, bool write)
{
    FSSpec spec;
    const OSErr error = MacFile::spec(path, &spec);

    if (error == fnfErr && write && Hfs::create(spec, MacFile::kCreator, 'TEXT') != noErr)
    {
        return nullptr;
    }

    if (error != noErr && !(error == fnfErr && write))
    {
        return nullptr;
    }

    return MacFile::open(spec, MacFile::Fork::Data, write);
}

const std::string& Mac9Files::programPath()
{
    static const std::string path = findProgram();

    return path;
}

std::string Mac9Files::programFolder()
{
    return programPath().substr(0, programPath().rfind(':'));
}

std::string Mac9Files::findProgram()
{
    Str255 name = {}; // the file the program's own resources are in
    FCBPBRec pb = {};
    pb.ioNamePtr = name;
    pb.ioRefNum = CurResFile();

    if (PBGetFCBInfoSync(&pb) != noErr)
    {
        return {};
    }

    return MacFolder{ pb.ioFCBVRefNum, pb.ioFCBParID }.path() + ":" + MacFile::text(name);
}

} // namespace updraft::macos9
