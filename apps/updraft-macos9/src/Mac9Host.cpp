#include "Mac9Host.h"

#include "MacApplication.h"
#include "MacArchive.h"
#include "MacFile.h"
#include "MacScript.h"
#include "MacTcp.h"
#include "updraft/lite/Files.h"

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <ctime>

#include <Events.h>
#include <Processes.h>
#include <TextUtils.h>

// Not in Retro68's own headers; from Inside Macintosh.
struct MapLocation { long latitude, longitude, gmtDelta; };
extern "C" pascal void ReadLocation(MapLocation *where);

namespace updraft::macos9 {

std::string Mac9Host::machineName() const   // as in the File Sharing control panel
{
    constexpr short kComputerName = -16413;
    const StringHandle name = GetString(kComputerName);
    return name ? MacFile::text(*name) : std::string();
}

std::string Mac9Host::systemVersion() const   // 0x0922 is 9.2.2
{
    long v = 0;
    if (Gestalt(gestaltSystemVersion, &v) != noErr) return {};
    const auto digit = [v](int shift) { return std::to_string(v >> shift & 0xf); };
    return (v >> 12 & 0xf ? digit(12) : std::string()) + digit(8) + "." + digit(4) + "." + digit(0);
}

long Mac9Host::secondsFromGmt()
{
    MapLocation where = {};
    ReadLocation(&where);
    const long low = where.gmtDelta & 0xffffff;   // the top byte is the summer time flag
    return low & 0x800000 ? low - 0x1000000 : low;
}

void Mac9Host::useLocalTime()
{
    const long east = secondsFromGmt(), size = std::labs(east);
    char zone[24];
    std::snprintf(zone, sizeof zone, "MAC%c%ld:%02ld", east > 0 ? '-' : '+', size / 3600, size / 60 % 60);   // POSIX counts westwards
    setenv("TZ", zone, 1);
    tzset();
}

// The Mac's clock shows local time.
base::TimePoint Mac9Host::now() const { return base::Time::now() - std::chrono::seconds(secondsFromGmt()); }
std::int64_t Mac9Host::uptimeSeconds() const { return TickCount() / 60; }

bool Mac9Host::makeFolder(const std::string &path) { return MacFile::makeFolder(path); }
bool Mac9Host::remove(const std::string &path) { return MacFile::remove(path); }
bool Mac9Host::rename(const std::string &from, const std::string &to) { return MacFile::rename(from, to); }

std::vector<lite::Host::Listed> Mac9Host::list(const std::string &folder) { return MacFile::list(folder); }

std::string Mac9Host::realPath(const std::string &folder) const
{
    FSSpec spec;
    return MacFile::spec(folder, &spec) == noErr ? MacFile::pathOf(spec) : folder;
}

std::unique_ptr<lite::Stream> Mac9Host::open(const std::string &path, bool write)
{
    FSSpec spec;
    const OSErr e = MacFile::spec(path, &spec);
    if (e == fnfErr && write && FSpCreate(&spec, MacFile::kCreator, 'TEXT', 0) != noErr) return nullptr;
    if (e != noErr && !(e == fnfErr && write)) return nullptr;
    return MacFile::open(spec, MacFile::Fork::Data, write);
}

std::unique_ptr<lite::Stream> Mac9Host::connect(const std::string &server, int port, std::string *why)
{
    return MacTcp::connect(server, port, kPatience, [this] { working({}); }, why);
}

std::string Mac9Host::programFolder()
{
    ProcessSerialNumber self = {0, kCurrentProcess};
    FSSpec spec = {};
    ProcessInfoRec info = {};
    info.processInfoLength = sizeof info;
    info.processAppSpec = &spec;
    if (GetProcessInformation(&self, &info) != noErr) return {};
    const std::string path = MacFile::pathOf(spec);
    return path.substr(0, path.rfind(':'));
}

std::string Mac9Host::refusal(const InstallerSpec &spec, const std::string &extension) const
{
    if (spec.type != InstallerSpec::Type::Custom) return "Only applications and AppleScripts can be installed here";
    if (!spec.args.empty()) return "Mac OS 9 cannot pass arguments to an installer";
    if (extension == ".applescript") return {};
    if (extension == ".sit") return spec.attended ? "An application from an archive (.sit) is installed without questions" : std::string();
    if (extension != ".bin") return "Only applications (.sit, or .bin as MacBinary) and AppleScripts (.applescript) can be installed here";
    return spec.attended ? std::string() : "Mac OS 9 cannot tell how an application ended: publish it as attended";
}

lite::RunResult Mac9Host::run(const lite::RunRequest &request)
{
    const std::string extension = lite::Paths::extension(request.file);
    if (extension == ".bin") return MacApplication::open(request);
    if (extension == ".sit") return MacArchive::install(*this, request, [this] { working({}); });
    lite::RunResult failed;
    const auto source = lite::Files::read(*this, request.file, MacScript::kMaxBytes, &failed.error);
    return source ? MacScript::run(*source, request.timeoutSeconds, [this] { working({}); }) : failed;
}

} // namespace updraft::macos9
