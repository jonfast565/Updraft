#include "Mac9Host.h"

#include "MacApplication.h"
#include "MacArchive.h"
#include "MacFile.h"
#include "MacSystem.h"
#include "MacScript.h"
#include "MacTcp.h"
#include "updraft/legacy/Files.h"

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <ctime>

#include <Events.h>
#include <Processes.h>
#include <TextUtils.h>

// Not in Retro68's own headers; from Inside Macintosh.
struct MapLocation
{
    long latitude, longitude, gmtDelta;
};

struct UnsignedWide
{
    unsigned long hi, lo;
};
#ifdef __m68k__
extern "C" pascal void ReadLocation(MapLocation* where) M68K_INLINE(0x205F, 0x203C, 0x000C, 0x00E4, 0xA051);
extern "C" pascal void Microseconds(UnsignedWide* sinceStart) M68K_INLINE(0xA193, 0x225F, 0x22C8, 0x2280);
#else
extern "C" pascal void ReadLocation(MapLocation* where);
extern "C" pascal void Microseconds(UnsignedWide* sinceStart);
#endif

namespace updraft::macos9
{

std::string Mac9Host::machineName() const // as in the File Sharing control panel
{
    constexpr short kComputerName = -16413;
    const StringHandle name = GetString(kComputerName);
    return name ? MacFile::text(*name) : std::string();
}

ComputerDetails Mac9Host::details() const
{
    constexpr short kOwnerName = -16096; // of the File Sharing control panel: there is no signing in
    ComputerDetails d;
    d.maker = "Apple";

    const StringHandle owner = GetString(kOwnerName);
    if (owner)
    {
        d.user = MacFile::text(*owner);
    }

    return d;
}

// The volume with the System is the first. The numbers are what old programs are told: at most 2 GB of a larger volume, so such a one is left out
// rather than reported wrong.
std::vector<Mac9Host::Volume> Mac9Host::volumes() const
{
    constexpr double kGib = 1024.0 * 1024 * 1024, kTold = 2.0 * kGib - 1024 * 1024;
    std::vector<Volume> out;

    for (short i = 1; i <= 32; ++i)
    {
        Str255 name = {};
        HParamBlockRec pb = {};
        pb.volumeParam.ioNamePtr = name;
        pb.volumeParam.ioVolIndex = i;

        if (PBHGetVInfoSync(&pb) != noErr)
        {
            break;
        }

        const double block = pb.volumeParam.ioVAlBlkSiz,
                     all = block * static_cast<unsigned short>(pb.volumeParam.ioVNmAlBlks);

        const bool local =
            pb.volumeParam.ioVDRefNum < 0 && pb.volumeParam.ioVFSID == 0; // the Mac's own file system, not a server's
        if (!local || all <= 0 || all >= kTold)
        {
            continue;
        }

        out.push_back(
        {
            MacFile::text(name), i == 1, all / kGib,
            (all - block * static_cast<unsigned short>(pb.volumeParam.ioVFrBlk)) / kGib
        });
    }

    return out;
}

std::string Mac9Host::systemVersion() const // 0x0922 is 9.2.2
{
    long v = 0;

    if (Gestalt(gestaltSystemVersion, &v) != noErr)
    {
        return {};
    }

    const auto digit = [v](int shift)
    {
        return std::to_string(v >> shift & 0xf);
    };

    return (v >> 12 & 0xf ? digit(12) : std::string()) + digit(8) + "." + digit(4) + "." + digit(0);
}

std::string Mac9Host::systemName() const // it is called Mac OS since 7.6
{
    const std::string v = systemVersion();
    return v.empty() ? v : (v < "7.6" && v[1] == '.' ? "System " : "Mac OS ") + v;
}

long Mac9Host::secondsFromGmt()
{
    MapLocation where = {};
    ReadLocation(&where);
    const long low = where.gmtDelta & 0xffffff; // the top byte is the summer time flag
    return low & 0x800000 ? low - 0x1000000 : low;
}

void Mac9Host::useLocalTime()
{
    const long east = secondsFromGmt(), size = std::labs(east);
    char zone[24];
    std::snprintf(zone, sizeof zone, "MAC%c%ld:%02ld", east > 0 ? '-' : '+', size / 3600,
                  size / 60 % 60); // POSIX counts westwards
    setenv("TZ", zone, 1);
    tzset();
}

// The Mac's clock shows local time.
base::TimePoint Mac9Host::now() const
{
    return base::Time::now() - std::chrono::seconds(secondsFromGmt());
}

std::int64_t Mac9Host::uptimeSeconds() const
{
    return TickCount() / 60;
}

bool Mac9Host::makeFolder(const std::string& path)
{
    return MacFile::makeFolder(path);
}

bool Mac9Host::remove(const std::string& path)
{
    return MacFile::remove(path);
}

// Another folder is left to the caller, who copies; but nobody can delete the application that runs, only move it.
bool Mac9Host::rename(const std::string& from, const std::string& to)
{
    return from == s_program ? MacFile::carry(from, to) : MacFile::rename(from, to);
}

std::vector<legacy::Host::Listed> Mac9Host::list(const std::string& folder)
{
    return MacFile::list(folder);
}

std::string Mac9Host::realPath(const std::string& folder) const
{
    FSSpec spec;
    return MacFile::spec(folder, &spec) == noErr ? MacFile::pathOf(spec) : folder;
}

std::unique_ptr<legacy::Stream> Mac9Host::open(const std::string& path, bool write)
{
    FSSpec spec;
    const OSErr e = MacFile::spec(path, &spec);

    if (e == fnfErr && write && Hfs::create(spec, MacFile::kCreator, 'TEXT') != noErr)
    {
        return nullptr;
    }

    if (e != noErr && !(e == fnfErr && write))
    {
        return nullptr;
    }

    return MacFile::open(spec, MacFile::Fork::Data, write);
}

std::unique_ptr<legacy::Stream> Mac9Host::connect(const std::string& server, int port, std::string* why)
{
    return MacTcp::connect(
        server, port, kPatience,
        [this]
        {
            working({});
            return goesOn();
        },
        why);
}

std::uint64_t Mac9Host::microseconds()
{
    if (MacSystem::before7())
    {
        return std::uint64_t(TickCount()) * 1000000 / 60;
    }

    UnsignedWide t = {};
    Microseconds(&t);
    return std::uint64_t(t.hi) << 32 | t.lo;
}

void Mac9Host::happened(const void* event, std::size_t size)
{
    m_tls.random().add(event, size);
    m_tls.random().number(microseconds());
}

void Mac9Host::gather(legacy::RandomPool& random)
{
    Point mouse = {};
    ProcessSerialNumber self = {};
    unsigned long now = 0;
    GetMouse(&mouse);

    if (!MacSystem::before7())
    {
        GetCurrentProcess(&self);
    }

    GetDateTime(&now);
    random.number(mouse);
    random.number(self);
    random.number(now);
    random.number(TickCount());
    random.number(FreeMem());
    random.number(MacSystem::before7() ? 0 : TempFreeMem());
    random.number(microseconds());
}

std::unique_ptr<legacy::Stream> Mac9Host::secured(std::unique_ptr<legacy::Stream> plain, const std::string& server,
                                                  std::string* why)
{
    m_tls.gather = &Mac9Host::gather;
    m_tls.clock = &Mac9Host::microseconds;
    return m_tls.over(std::move(plain), server, why);
}

std::string Mac9Host::programFolder()
{
    return s_program.substr(0, s_program.rfind(':'));
}

std::string Mac9Host::programPath()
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

std::string Mac9Host::refusal(const InstallerSpec& spec, const std::string& extension) const
{
    if (spec.type != InstallerSpec::Type::Custom)
    {
        return "Only applications and AppleScripts can be installed here";
    }

    if (!spec.args.empty())
    {
        return "Mac OS cannot pass arguments to an installer";
    }

    if (extension == ".applescript")
    {
        return {};
    }

    if (extension == ".sit")
    {
        return spec.attended ? "An application from an archive (.sit) is installed without questions" : std::string();
    }

    if (extension != ".bin")
    {
        return "Only applications (.sit, or .bin as MacBinary) and AppleScripts (.applescript) can be installed here";
    }

    return spec.attended ? std::string() : "Mac OS cannot tell how an application ended: publish it as attended";
}

legacy::RunResult Mac9Host::run(const legacy::RunRequest& request)
{
    const std::string extension = legacy::Paths::extension(request.file);

    if (extension == ".bin")
    {
        return MacApplication::open(request);
    }

    if (extension == ".sit")
    {
        return MacArchive::install(*this, request,
                                   [this]
                                   {
                                       working({});
                                   });
    }

    legacy::RunResult failed;
    const auto source = legacy::Files::read(*this, request.file, MacScript::kMaxBytes, &failed.error);
    return source ? MacScript::run(*source, request.timeoutSeconds,
                                   [this]
                                   {
                                       working({});
                                   })
                  : failed;
}

legacy::RunResult Mac9Host::runInstalled(const legacy::RunRequest& request)
{
    using End = legacy::RunResult::End;

    if (!request.args.empty())
    {
        return { End::NotStarted, -1, "Mac OS cannot pass arguments" };
    }

    FSSpec spec;

    if (MacFile::spec(request.file, &spec) != noErr)
    {
        return { End::NotStarted, -1, request.file + " is not on this Mac" };
    }

    if (tellsHowItEnded(request.file))
    {
        return run(request);
    }

    const legacy::RunResult r = MacApplication::start(spec);
    return r.end == End::Unknown ? legacy::RunResult{ r.end, -1, "Mac OS cannot tell how an application ended" } : r;
}

} // namespace updraft::macos9
