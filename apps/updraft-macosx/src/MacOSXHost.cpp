#include "MacOSXHost.h"

#include "SteadyTime.h"

#include "AppInstaller.h"
#include "CodeSign.h"
#include "Tcp.h"
#include "updraft/legacy/BsdDatagrams.h"

#include <cerrno>
#include <climits>
#include <cstdlib>
#include <cstring>

#include <SystemConfiguration/SystemConfiguration.h>
#include <dirent.h>
#include <fcntl.h>
#include <mach-o/dyld.h>
#include <signal.h>
#include <sys/mount.h>
#include <sys/param.h>
#include <sys/stat.h>
#include <sys/sysctl.h>
#include <sys/time.h>
#include <sys/wait.h>
#include <unistd.h>
#include <algorithm>

namespace updraft::macosx
{

using legacy::RunRequest;
using legacy::RunResult;

namespace
{

constexpr int kCannotStart = 127; // as a shell says it

}

std::string MacOSXHost::machineName() const // as in the Sharing preferences; the network's name for it can change
{
    const CFStringRef name = SCDynamicStoreCopyComputerName(nullptr, nullptr);

    if (!name)
    {
        return {};
    }

    char text[512] = {};
    const bool read = CFStringGetCString(name, text, sizeof text, kCFStringEncodingUTF8);

    CFRelease(name);
    return read ? std::string(text) : std::string();
}

std::string MacOSXHost::person()
{
    const CFStringRef user = SCDynamicStoreCopyConsoleUser(nullptr, nullptr, nullptr);

    if (!user)
    {
        return {};
    }

    char text[256] = {};
    const bool read = CFStringGetCString(user, text, sizeof text, kCFStringEncodingUTF8);

    CFRelease(user);
    return read && std::strcmp(text, "loginwindow") != 0 ? std::string(text) : std::string();
}

ComputerDetails MacOSXHost::details() const
{
    const auto kernel = [](const char* name)
    {
        char text[256] = {};
        std::size_t size = sizeof text - 1;

        return sysctlbyname(name, text, &size, nullptr, 0) == 0 ? std::string(text) : std::string();
    };

    ComputerDetails details;
    details.maker = "Apple";
    details.model = kernel("hw.model");
    details.processor = kernel("machdep.cpu.brand_string"); // PowerPC has none
    details.user = person();

    return details;
}

// What the kernel knows of them, so a server that is gone holds nobody up. On these systems a volume has its space to
// itself.
std::vector<MacOSXHost::Volume> MacOSXHost::volumes() const
{
    constexpr double kGib = 1024.0 * 1024 * 1024;
    struct statfs* mounted = nullptr;
    const int n = getmntinfo(&mounted, MNT_NOWAIT);
    std::vector<Volume> out;

    for (int i = 0; i < n; ++i)
    {
        const struct statfs& one = mounted[i];
        const std::string type = one.f_fstypename;
        const bool system = std::strcmp(one.f_mntonname, "/") == 0;

        const bool stores = type == "hfs" || type == "ufs" || type == "msdos" || type == "apfs";
        if (!stores || !(one.f_flags & MNT_LOCAL) || (!system && (one.f_flags & (MNT_RDONLY | MNT_DONTBROWSE))))
        {
            continue;
        }

        out.push_back(
        {
            one.f_mntonname, system, double(one.f_blocks) * one.f_bsize / kGib,
            (double(one.f_blocks) - double(one.f_bfree)) * one.f_bsize / kGib
        });
    }

    return out;
}

legacy::Host::Heard MacOSXHost::tell(const Notice& n)
{
    const auto text = [](const std::string& s)
    {
        return CFStringCreateWithCString(nullptr, s.c_str(), kCFStringEncodingUTF8);
    };

    const CFStringRef title = text(n.title);
    const CFStringRef body = text(n.text + "\n\nFrom " + n.who);
    CFOptionFlags said = kCFUserNotificationCancelResponse;
    const CFStringRef yes = n.yes.empty() ? nullptr : text(n.yes);
    const bool shown = title && body &&
                       CFUserNotificationDisplayAlert(n.seconds, kCFUserNotificationNoteAlertLevel, nullptr, nullptr,
                                                      nullptr, title, body, nullptr, yes, nullptr, &said) == 0;

    if (title)
    {
        CFRelease(title);
    }

    if (body)
    {
        CFRelease(body);
    }

    if (yes)
    {
        CFRelease(yes);
    }

    const CFOptionFlags button = said & 3;

    if (!shown || (button != kCFUserNotificationDefaultResponse && button != kCFUserNotificationAlternateResponse))
    {
        return Heard::Nobody;
    }

    return button == kCFUserNotificationAlternateResponse ? Heard::Yes : Heard::Closed;
}

std::int64_t MacOSXHost::uptimeMilliseconds() const
{
    timeval started = {};
    std::size_t size = sizeof started;
    int what[] = { CTL_KERN, KERN_BOOTTIME };

    timeval now = {};

    if (sysctl(what, 2, &started, &size, nullptr, 0) != 0 || gettimeofday(&now, nullptr) != 0)
    {
        return 0;
    }

    return std::int64_t(now.tv_sec - started.tv_sec) * 1000 + (now.tv_usec - started.tv_usec) / 1000;
}

bool MacOSXHost::commit(std::FILE* file)
{
    return fcntl(fileno(file), F_FULLFSYNC) == 0 || fsync(fileno(file)) == 0;
}

// The new name is on the disk too when this returns.
bool MacOSXHost::rename(const std::string& from, const std::string& to)
{
    if (::rename(from.c_str(), to.c_str()) != 0)
    {
        return false;
    }

    const int folder = ::open(to.substr(0, to.rfind('/') + 1).c_str(), O_RDONLY);

    if (folder < 0)
    {
        return true;
    }

    fsync(folder);
    close(folder);
    return true;
}

bool MacOSXHost::makeFolder(const std::string& path)
{
    struct stat info;
    if (stat(path.c_str(), &info) == 0)
    {
        return S_ISDIR(info.st_mode);
    }

    const std::size_t cut = path.rfind('/');
    if (cut != std::string::npos && cut > 0 && !makeFolder(path.substr(0, cut)))
    {
        return false;
    }

    return mkdir(path.c_str(), 0755) == 0;
}

std::unique_ptr<legacy::Stream> MacOSXHost::openPrivate(const std::string& path)
{
    unlink(path.c_str()); // one that is there would keep its own permissions

    const int made = ::open(path.c_str(), O_WRONLY | O_CREAT | O_EXCL, 0600);

    if (made < 0)
    {
        return nullptr;
    }

    return streamOf(fdopen(made, "wb"));
}

std::vector<legacy::Host::Listed> MacOSXHost::list(const std::string& folder)
{
    std::vector<Listed> out;
    DIR* all = opendir(folder.c_str());

    if (!all)
    {
        return out;
    }

    while (const dirent* otherDirent = readdir(all))
    {
        struct stat info;
        if (lstat((folder + "/" + otherDirent->d_name).c_str(), &info) == 0 && S_ISREG(info.st_mode))
        {
            out.push_back({ otherDirent->d_name, std::int64_t(info.st_size), std::int64_t(info.st_mtime) });
        }
    }

    closedir(all);
    return out;
}

// Looked at once it is open: this runs as root, and others may write to the folder a log is in.
std::unique_ptr<legacy::Stream> MacOSXHost::openLog(const std::string& path)
{
    const int fd = ::open(path.c_str(), O_RDONLY | O_NOFOLLOW | O_NONBLOCK);

    struct stat info;
    if (fd >= 0 && fstat(fd, &info) == 0 && S_ISREG(info.st_mode) && info.st_nlink == 1)
    {
        return streamOf(fdopen(fd, "rb"));
    }

    if (fd >= 0)
    {
        close(fd);
    }

    return nullptr;
}

std::string MacOSXHost::realPath(const std::string& folder) const
{
    char real[PATH_MAX];

    return realpath(folder.c_str(), real) ? std::string(real) : folder;
}

std::string MacOSXHost::systemVersion() const
{
    std::FILE* file = std::fopen("/System/Library/CoreServices/SystemVersion.plist", "rb");
    char text[4096] = {};

    if (!file)
    {
        return {};
    }

    std::fread(text, 1, sizeof text - 1, file);
    std::fclose(file);

    const char* at = std::strstr(text, "<key>ProductVersion</key>");
    at = at ? std::strstr(at, "<string>") : nullptr;

    if (!at)
    {
        return {};
    }

    at += std::strlen("<string>");
    return std::string(at, std::strspn(at, "0123456789."));
}

legacy::FarScreen::Ground MacOSXHost::ground()
{
    const auto start = [this]
    {
        return m_helper.start();
    };

    const auto stop = [this]
    {
        m_helper.stop();
    };

    // not the time of day, which somebody may set
    const auto milliseconds = []
    {
        return SteadyTime::milliseconds();
    };

    const auto rest = [](int ms)
    {
        usleep(useconds_t(std::max(ms, 0)) * 1000);
    };

    return { start, stop, milliseconds, rest };
}

std::unique_ptr<legacy::Datagrams> MacOSXHost::datagrams()
{
    const auto pause = [this]
    {
        return goesOn();
    };

    return std::make_unique<legacy::BsdDatagrams>(pause);
}

std::unique_ptr<legacy::Stream> MacOSXHost::connect(const std::string& server, int port, std::string* why)
{
    return Tcp::connect(server, port, kPatience, why);
}

std::unique_ptr<legacy::Stream> MacOSXHost::secured(std::unique_ptr<legacy::Stream> plain, const std::string& server,
                                                    std::string* why)
{
    m_tls.gather = [](legacy::RandomPool& random)
    {
        char bytes[32];
        const int opened = ::open("/dev/urandom", O_RDONLY);

        if (opened >= 0 && ::read(opened, bytes, sizeof bytes) == long(sizeof bytes))
        {
            random.trust(bytes, sizeof bytes);
        }

        if (opened >= 0)
        {
            ::close(opened);
        }
    };

    return m_tls.over(std::move(plain), server, why);
}

std::string MacOSXHost::programFolder()
{
    char path[PATH_MAX];
    char real[PATH_MAX];

    std::uint32_t size = sizeof path;
    if (_NSGetExecutablePath(path, &size) != 0 || !realpath(path, real))
    {
        return {};
    }

    const std::string text(real);

    return text.substr(0, text.rfind('/'));
}

std::string MacOSXHost::distrust(const std::string& folder)
{
    if (geteuid() != 0)
    {
        return {};
    }

    const std::string settings = folder + "/config.jsn";
    for (const std::string& path : { folder, settings, folder + "/updraft-client" })
    {
        struct stat info;

        if (lstat(path.c_str(), &info) != 0)
        {
            if (path == settings && errno == ENOENT) // not set up yet, and nobody else can put one into this folder
            {
                continue;
            }

            return "Cannot look at " + path;
        }

        const bool plain = S_ISDIR(info.st_mode) || S_ISREG(info.st_mode);
        if (!plain || info.st_uid != 0 || (info.st_mode & (S_IWGRP | S_IWOTH)))
        {
            return "Others can change " + path + ": it must belong to root";
        }
    }

    return {};
}

std::string MacOSXHost::refusal(const InstallerSpec& spec, const std::string& extension) const
{
    using Type = InstallerSpec::Type;
    const bool package = extension == ".pkg" && spec.type == Type::Pkg;
    const bool script =
        (extension == ".sh" || extension == ".bash" || extension == ".zsh" || extension == ".applescript") &&
        spec.type == Type::Custom;

    const bool holdsOne = AppInstaller::takes(extension) && spec.type == Type::Custom;
    if (!package && !script && !holdsOne)
    {
        return "Only packages (.pkg), applications (.dmg, .sit) and scripts (.sh, .applescript) can be installed here";
    }

    if (spec.attended)
    {
        return "Installers that ask questions cannot run here";
    }

    return !script && !spec.args.empty() ? "Only scripts take arguments here" : std::string();
}

bool MacOSXHost::checks(const InstallerSpec::Signer& signer, const std::string& extension) const
{
    return CodeSign::isTeam(signer.teamId) &&
           (extension == ".pkg" ? CodeSign::readsPackages()
                                : AppInstaller::takes(extension) && CodeSign::readsApplications());
}

// What is in an archive is checked by AppInstaller, after it is unpacked and before it is put in place.
std::string MacOSXHost::problem(const std::string& file, const InstallerSpec::Signer& signer)
{
    return legacy::Paths::extension(file) == ".pkg" ? CodeSign::package(file, signer.teamId) : std::string();
}

std::vector<std::string> MacOSXHost::commandLine(const RunRequest& request)
{
    const std::string extension = legacy::Paths::extension(request.file);

    if (extension == ".pkg")
    {
        return packageLine(request.file);
    }

    // As the agent runs them: without anybody's own settings.
    std::vector<std::string> line{ "/usr/bin/osascript" };

    if (extension == ".sh")
    {
        line = { "/bin/sh" };
    }

    if (extension == ".bash")
    {
        line = { "/bin/bash", "--noprofile", "--norc" };
    }

    if (extension == ".zsh")
    {
        line = { "/bin/zsh", "-f" };
    }

    line.push_back(request.file);
    line.insert(line.end(), request.args.begin(), request.args.end());
    return line;
}

// The child, after fork: nothing of ours stays open, and it leads a group of its own, so a time limit ends all of it.
void MacOSXHost::become(char* const* argv, const char* folder, int output)
{
    static char path[] = "PATH=/usr/bin:/bin:/usr/sbin:/sbin";
    static char home[] = "HOME=/var/root";
    static char lang[] = "LANG=en_US.UTF-8";
    static char* const environment[] = { path, home, lang, nullptr };

    setsid();

    const int nothing = ::open("/dev/null", O_RDWR);
    for (int fd = 0; fd < 3; ++fd)
    {
        dup2(fd > 0 && output >= 0 ? output : nothing, fd);
    }

    for (int fd = getdtablesize() - 1; fd > 2; --fd)
    {
        close(fd);
    }

    if (chdir(folder) == 0)
    {
        execve(argv[0], argv, environment);
    }

    _exit(kCannotStart);
}

RunResult MacOSXHost::run(const RunRequest& request)
{
    if (AppInstaller::takes(legacy::Paths::extension(request.file)))
    {
        return AppInstaller(*this, request).install();
    }

    return execute(commandLine(request), request.folder, request.timeoutSeconds, request.output);
}

RunResult MacOSXHost::runInstalled(const RunRequest& request)
{
    std::vector<std::string> line{ request.file };

    line.insert(line.end(), request.args.begin(), request.args.end());

    if (!request.attended)
    {
        return execute(line, request.start(), request.timeoutSeconds);
    }

    if (access(request.file.c_str(), X_OK) != 0)
    {
        return { RunResult::End::NotStarted, -1, request.file + " is not on this Mac" };
    }

    line.insert(line.begin(), { "/bin/sh", "-c", "\"$0\" \"$@\" &" }); // goes on without us

    const RunResult result = execute(line, request.start(), request.timeoutSeconds);

    return result.end == RunResult::End::Exited && result.exitCode == 0 ? RunResult{ RunResult::End::Unknown, -1, {} }
                                                                        : result;
}

bool MacOSXHost::replaces(const std::string& extension) const
{
    return AppInstaller::takes(extension);
}

// Only to say which one it is: SystemWeb hands the whole of these settings to the system.
legacy::ProxySettings MacOSXHost::proxies() const
{
    legacy::ProxySettings found;
    const CFDictionaryRef all = SCDynamicStoreCopyProxies(nullptr);

    if (!all)
    {
        return found;
    }

    const auto number = [all](CFStringRef key)
    {
        int n = 0;
        const void* getValue = CFDictionaryGetValue(all, key);

        return getValue && CFGetTypeID(getValue) == CFNumberGetTypeID() &&
                       CFNumberGetValue(static_cast<CFNumberRef>(getValue), kCFNumberIntType, &n)
                   ? n
                   : 0;
    };

    const auto text = [](const void* v)
    {
        char s[256] = {};

        return v && CFGetTypeID(v) == CFStringGetTypeID() &&
                       CFStringGetCString(static_cast<CFStringRef>(v), s, sizeof s, kCFStringEncodingUTF8)
                   ? std::string(s)
                   : std::string();
    };

    const std::string server = text(CFDictionaryGetValue(all, kSCPropNetProxiesHTTPProxy));
    if (number(kSCPropNetProxiesHTTPEnable) && !server.empty())
    {
        found =
            legacy::ProxySettings::fromWindows(server + ":" + std::to_string(number(kSCPropNetProxiesHTTPPort)), "");
    }

    const void* list = CFDictionaryGetValue(all, kSCPropNetProxiesExceptionsList);
    const CFArrayRef exceptions =
        list && CFGetTypeID(list) == CFArrayGetTypeID() ? static_cast<CFArrayRef>(list) : nullptr;
    for (CFIndex i = 0; exceptions && i < CFArrayGetCount(exceptions); ++i)
    {
        found.exceptions.push_back(text(CFArrayGetValueAtIndex(exceptions, i)));
    }

    found.simpleNames = number(kSCPropNetProxiesExcludeSimpleHostnames) != 0;
    CFRelease(all);
    return found;
}

RunResult MacOSXHost::execute(std::vector<std::string> line, const std::string& folder, int timeoutSeconds,
                              const std::string& output)
{
    if (access(line[0].c_str(), X_OK) != 0)
    {
        return { RunResult::End::NotStarted, -1, line[0] + " is not on this Mac" };
    }

    std::vector<char*> argv;

    for (std::string& a : line)
    {
        argv.push_back(a.data());
    }

    argv.push_back(nullptr);

    const int out = output.empty() ? -1 : ::open(output.c_str(), O_WRONLY | O_TRUNC | O_APPEND);
    const pid_t child = fork();

    if (child == 0)
    {
        become(argv.data(), folder.c_str(), out);
    }

    if (out >= 0)
    {
        close(out);
    }

    if (child < 0)
    {
        return { RunResult::End::NotStarted, -1, std::string("Could not be started: ") + std::strerror(errno) };
    }

    return wait(child, timeoutSeconds);
}

RunResult MacOSXHost::resultOf(int status)
{
    if (WIFEXITED(status) && WEXITSTATUS(status) != kCannotStart)
    {
        return { RunResult::End::Exited, WEXITSTATUS(status), {} };
    }

    return
    {
        RunResult::End::NotStarted, -1,
        WIFSIGNALED(status) ? "Stopped by signal " + std::to_string(WTERMSIG(status)) : "Could not be started"
    };
}

RunResult MacOSXHost::wait(int child, int seconds)
{
    constexpr useconds_t kStep = 100 * 1000;
    constexpr int kGrace = 50; // steps between asking it to end and ending it
    const std::int64_t steps = std::int64_t(seconds) * 1000000 / kStep;
    int status = 0;

    for (std::int64_t i = 0; i < steps + kGrace; ++i)
    {
        const pid_t ended = waitpid(child, &status, WNOHANG);

        if (ended == child && i > steps)
        {
            break;
        }

        if (ended == child)
        {
            return resultOf(status);
        }

        if (i == steps)
        {
            kill(-child, SIGTERM);
        }

        usleep(kStep);
    }

    kill(-child, SIGKILL); // whatever is left of its group

    while (waitpid(child, &status, 0) < 0 && errno == EINTR)
    {
    }

    return { RunResult::End::TimedOut, -1, {} };
}

} // namespace updraft::macosx
