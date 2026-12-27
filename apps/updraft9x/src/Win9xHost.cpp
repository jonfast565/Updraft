#include "Win9xHost.h"

#include "BatchWrapper.h"
#include "Authenticode.h"
#include "NtSigner.h"
#include "NtSystem.h"
#include "NtWeb.h"
#include "SystemDll.h"
#include "SystemProxy.h"
#include "SystemRandom.h"
#include "Winsock.h"
#include "updraft/base/Text.h"
#include "updraft/legacy/Charset.h"
#include "updraft/legacy/Files.h"

#include <algorithm>
#include <cstring>
#include <fcntl.h>
#include <io.h>
#include <windows.h>

namespace updraft::win9x
{

using legacy::Files;
using legacy::RunRequest;
using legacy::RunResult;

namespace
{

class Win
{
public:
    static std::string error(const char* what)
    {
        return std::string(what) + " (Windows error " + std::to_string(GetLastError()) + ")";
    }

    // The 8.3 path of something that exists: COMMAND.COM cannot start a long one.
    static std::string shortPath(const std::string& path) { return NtSystem::shortPath(path); }

    static bool ascii(const std::string& s)
    {
        return std::all_of(s.begin(), s.end(),
                           [](char c)
                           {
                               return c >= 0x20 && c < 0x7f;
                           });
    }

    // One argument as the C runtime of the started program splits it: backslashes only matter before a quote.
    static std::string quoted(const std::string& a)
    {
        if (!a.empty() && a.find_first_of(" \t\"") == std::string::npos)
        {
            return a;
        }

        std::string out = "\"";
        std::size_t slashes = 0;

        for (const char c : a)
        {
            if (c == '"')
            {
                out.append(slashes + 1, '\\');
            }

            slashes = c == '\\' ? slashes + 1 : 0;
            out += c;
        }

        return out.append(slashes, '\\') + '"';
    }

    // A 32-bit program ends with a code that can be trusted; for a 16-bit or DOS one Windows makes one up.
    static bool is32Bit(const std::string& file)
    {
        char head[64] = {}, mark[4] = {};
        std::FILE* f = std::fopen(file.c_str(), "rb");

        if (!f)
        {
            return false;
        }

        long at = 0;
        const bool read = std::fread(head, 1, sizeof head, f) == sizeof head && std::memcmp(head, "MZ", 2) == 0 &&
                          (std::memcpy(&at, head + 60, 4), at > 0) && std::fseek(f, at, SEEK_SET) == 0 &&
                          std::fread(mark, 1, 4, f) == 4;
        std::fclose(f);
        return read && std::memcmp(mark, "PE\0\0", 4) == 0;
    }
};

} // namespace

std::string Win9xHost::machineName() const
{
    char name[MAX_COMPUTERNAME_LENGTH + 1];
    DWORD n = sizeof name;
    return GetComputerNameA(name, &n) ? std::string(name, n) : std::string();
}

namespace
{

// A message box that goes away by itself.
class TimedBox
{
public:
    static bool closed(const std::string& title, const std::string& text, int seconds)
    {
        s_late = false;
        s_title = title;
        const UINT_PTR timer =
            SetTimer(nullptr, 0, UINT(seconds) * 1000, &TimedBox::late); // the box's own loop calls it

        if (!timer)
        {
            return false; // nobody may be there, and it would stand for ever
        }

        const int said = MessageBoxA(nullptr, text.c_str(), title.c_str(),
                                     MB_OK | MB_ICONINFORMATION | MB_SETFOREGROUND | MB_TOPMOST);
        KillTimer(nullptr, timer);
        return said == IDOK && !s_late;
    }

private:
    static void CALLBACK late(HWND, UINT, UINT_PTR, DWORD)
    {
        const HWND box = FindWindowA(nullptr, s_title.c_str());
        DWORD process = 0;

        if (box)
        {
            GetWindowThreadProcessId(box, &process);
        }

        if (process != GetCurrentProcessId())
        {
            return;
        }

        s_late = true;
        PostMessageA(box, WM_CLOSE, 0, 0);
    }

    static inline bool s_late = false;
    static inline std::string s_title;
};

} // namespace

bool Win9xHost::tell(const Notice& n)
{
    const auto shown = [this](const std::string& text)
    {
        return legacy::Charset::display(text, charset());
    };

    return TimedBox::closed(shown("Message from " + n.who),
                            base::Text::replaceAll(shown(n.title + "\n\n" + n.text), "\n", "\r\n"), n.seconds);
}

// On NT this client runs as the system or as an administrator, which says nothing about who is signed in.
ComputerDetails Win9xHost::details() const
{
    ComputerDetails d;

    char text[256] = {};
    DWORD size = sizeof text;
    const auto user =
        NtSystem::version() == 0 ? SystemDll::find<decltype(::GetUserNameA)>("advapi32.dll", "GetUserNameA") : nullptr;
    if (user && user(text, &size))
    {
        d.user = text;
    }

    const std::string processor = "HKLM\\HARDWARE\\DESCRIPTION\\System\\CentralProcessor\\0";
    for (const char* name : { "ProcessorNameString", "Identifier" })
    {
        if (const auto said = WinRegistry().read(processor, name); said && said->type == REG_SZ && d.processor.empty())
        {
            d.processor = said->bytes.c_str();
        }
    }

    return d;
}

// By clusters: GetDiskFreeSpaceEx is not on the first Windows 95. Before Windows 95 OSR 2 a drive has at most 2 GB, so the numbers fit; where
// the newer call exists it is asked, because the older one stops at 2 GB there.
std::vector<Win9xHost::Volume> Win9xHost::volumes() const
{
    constexpr double kGib = 1024.0 * 1024 * 1024;
    using Newer = BOOL WINAPI(LPCSTR, PULARGE_INTEGER, PULARGE_INTEGER, PULARGE_INTEGER);
    Newer* const newer = SystemDll::find<Newer>("kernel32.dll", "GetDiskFreeSpaceExA");
    char windows[MAX_PATH] = {};
    const char system = GetWindowsDirectoryA(windows, sizeof windows) > 0 ? windows[0] : 'C';
    std::vector<Volume> out;

    const DWORD drives = GetLogicalDrives();
    for (int i = 0; i < 26; ++i)
    {
        const char root[] = { char('A' + i), ':', '\\', 0 };

        if (!(drives & (1u << i)) || GetDriveTypeA(root) != DRIVE_FIXED)
        {
            continue;
        }

        DWORD sectors = 0, bytes = 0, unused = 0, clusters = 0;
        ULARGE_INTEGER mine = {}, total = {}, left = {};
        double all = 0, free = 0;

        if (newer && newer(root, &mine, &total, &left))
        {
            all = double(total.HighPart) * 4294967296.0 + double(total.LowPart);
            free = double(left.HighPart) * 4294967296.0 + double(left.LowPart);
        }
        else if (GetDiskFreeSpaceA(root, &sectors, &bytes, &unused, &clusters))
        {
            all = double(clusters) * sectors * bytes;
            free = double(unused) * sectors * bytes;
        }

        if (all > 0)
        {
            out.push_back({ std::string(root, 2), root[0] == (system & ~0x20), all / kGib, (all - free) / kGib });
        }
    }

    return out;
}

std::string Win9xHost::programFolder()
{
    char path[MAX_PATH];
    const DWORD n = GetModuleFileNameA(nullptr, path, sizeof path);
    const std::string s(path, n);
    return s.substr(0, s.rfind('\\'));
}

// NT lets a program that runs be renamed out of the way.
bool Win9xHost::replacesRunning() const
{
    return NtSystem::version() > 0;
}

std::int64_t Win9xHost::uptimeSeconds() const
{
    return GetTickCount() / 1000;
}

bool Win9xHost::commit(std::FILE* file)
{
    return _commit(_fileno(file)) == 0;
}

bool Win9xHost::makeFolder(const std::string& path)
{
    const DWORD found = GetFileAttributesA(path.c_str());
    if (found != INVALID_FILE_ATTRIBUTES)
    {
        return found & FILE_ATTRIBUTE_DIRECTORY;
    }

    const std::size_t cut = path.rfind('\\');
    if (cut != std::string::npos && cut > 2 && !makeFolder(path.substr(0, cut)))
    {
        return false;
    }

    return CreateDirectoryA(path.c_str(), nullptr) != 0;
}

std::unique_ptr<legacy::Stream> Win9xHost::openPrivate(const std::string& path)
{
    const HANDLE made = NtSystem::createPrivate(path);
    if (made != INVALID_HANDLE_VALUE)
    {
        CloseHandle(made); // written through the usual way: opening it to write keeps its permissions
    }
    else if (NtSystem::version() >= 5)
    {
        return nullptr; // somebody holds a file of that name open; before Windows 2000 there is no such way
    }

    return open(path, true);
}

std::vector<legacy::Host::Listed> Win9xHost::list(const std::string& folder)
{
    std::vector<Listed> out;
    WIN32_FIND_DATAA f;
    const HANDLE h = FindFirstFileA(paths().join(folder, "*").c_str(), &f);

    if (h == INVALID_HANDLE_VALUE)
    {
        return out;
    }

    const auto whole = [](DWORD high, DWORD low)
    {
        return std::int64_t(high) << 32 | low;
    };

    do
    {
        if (f.dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT))
        {
            continue;
        }

        out.push_back(
        {
            f.cFileName, whole(f.nFileSizeHigh, f.nFileSizeLow),
            whole(LONG(f.ftLastWriteTime.dwHighDateTime), f.ftLastWriteTime.dwLowDateTime)
        });
    } while (FindNextFileA(h, &f));

    FindClose(h);
    return out;
}

// Looked at once it is open, so nobody can put a link there in between.
std::unique_ptr<legacy::Stream> Win9xHost::openLog(const std::string& path)
{
    const HANDLE h = CreateFileA(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING,
                                 NtSystem::version() >= 5 ? FILE_FLAG_OPEN_REPARSE_POINT : 0, nullptr);

    if (h == INVALID_HANDLE_VALUE)
    {
        return nullptr;
    }

    BY_HANDLE_FILE_INFORMATION i = {};
    const bool plain = GetFileType(h) == FILE_TYPE_DISK && GetFileInformationByHandle(h, &i) && i.nNumberOfLinks <= 1 &&
                       !(i.dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT));
    const int fd = plain ? _open_osfhandle(reinterpret_cast<std::intptr_t>(h), _O_RDONLY | _O_BINARY) : -1;

    if (fd < 0)
    {
        CloseHandle(h);
        return nullptr;
    }

    return streamOf(_fdopen(fd, "rb"));
}

std::string Win9xHost::realPath(const std::string& folder) const
{
    const std::string s = Win::shortPath(folder);
    return s.empty() ? folder : s;
}

std::string Win9xHost::printed(const std::string& output) const
{
    std::string text = output;

    if (!text.empty())
    {
        OemToCharBuffA(text.data(), text.data(), DWORD(text.size()));
    }

    return legacy::Charset::toUtf8(text, charset());
}

std::string Win9xHost::systemVersion() const
{
    const DWORD v = GetVersion();
    const bool nt = !(v & 0x80000000);
    const std::string number = std::to_string(v & 0xff) + "." + std::to_string(v >> 8 & 0xff);
    return nt ? number + "." + std::to_string(v >> 16) : number;
}

std::unique_ptr<legacy::Stream> Win9xHost::connect(const std::string& server, int port, std::string* why)
{
    return Winsock::connect(
        server, port, kPatience,
        [this]
        {
            return goesOn();
        },
        why);
}

std::string Win9xHost::refusal(const InstallerSpec& spec, const std::string& extension) const
{
    using Type = InstallerSpec::Type;
    const bool nt = UPDRAFT_NT_SCRIPTS;
    const bool script = spec.type == Type::Custom && (extension == ".bat" || (nt && extension == ".cmd"));
    const bool program =
        extension == ".exe" && (spec.type == Type::Custom || spec.type == Type::Nsis || spec.type == Type::Inno);
    const bool package = extension == ".msi" && spec.type == Type::Msi;

    if (!script && !program && !package)
    {
        return nt ? "Only .exe and .msi installers and .bat and .cmd scripts can run here"
                  : "Only .exe and .msi installers and .bat scripts can run here";
    }

    if (package && NtSystem::systemFile("msiexec.exe").empty())
    {
        return "This computer has no Windows Installer";
    }

    if (package && !spec.args.empty())
    {
        return "A .msi takes no arguments here";
    }

    if (!Win::ascii(spec.root) || !std::all_of(spec.args.begin(), spec.args.end(), Win::ascii))
    {
        return "The arguments must be plain ASCII here";
    }

    return script ? BatchWrapper::refusal(spec.args) : std::string();
}

std::string Win9xHost::distrust(const std::string& folder)
{
    for (const char* file : { "", "\\config.jsn", "\\" UPDRAFT_CLIENT })
    {
        if (const std::string why = NtSystem::distrust(folder + file); !why.empty())
        {
            return why;
        }
    }

    return {};
}

Win9xHost::Ended Win9xHost::start(std::string line, const RunRequest& request, bool minimized)
{
    Ended e;
    STARTUPINFOA si = {};
    PROCESS_INFORMATION pi = {};
    si.cb = sizeof si;
    si.dwFlags = STARTF_USESHOWWINDOW;
    si.wShowWindow = minimized ? SW_SHOWMINNOACTIVE : SW_SHOWNORMAL;
    const NtJob job;
    const UINT mode = SetErrorMode(0); // a started program gets the usual error messages, not this one's silence
    e.started =
        CreateProcessA(nullptr, line.data(), nullptr, nullptr, FALSE, CREATE_NEW_CONSOLE | (job ? CREATE_SUSPENDED : 0),
                       nullptr, request.start().c_str(), &si, &pi) != 0;

    if (!e.started)
    {
        e.error = GetLastError() == ERROR_ELEVATION_REQUIRED ? "It needs an administrator"
                                                             : Win::error("Could not be started");
    }

    SetErrorMode(mode);

    if (!e.started)
    {
        return e;
    }

    const bool whole = job.add(pi.hProcess);

    if (job)
    {
        ResumeThread(pi.hThread);
    }

    CloseHandle(pi.hThread);

    if (!request.attended)
    {
        e.inTime = NtSystem::ended(pi.hProcess, DWORD(request.timeoutSeconds) * 1000);

        // Windows 95 has no way to stop what the program itself started
        if (!e.inTime && whole)
        {
            job.end();
        }
        else if (!e.inTime)
        {
            TerminateProcess(pi.hProcess, 1);
        }
        else if (!GetExitCodeProcess(pi.hProcess, &e.code))
        {
            e.code = DWORD(-1);
        }
    }

    CloseHandle(pi.hProcess);
    return e;
}

RunResult Win9xHost::run(const RunRequest& request)
{
    const std::string extension = legacy::Paths::extension(request.file);
    if (extension != ".bat" && extension != ".cmd")
    {
        return runProgram(request);
    }

    return UPDRAFT_NT_SCRIPTS ? runCommandScript(request) : runScript(request);
}

RunResult Win9xHost::runInstalled(const RunRequest& request)
{
    if (GetFileAttributesA(request.file.c_str()) == INVALID_FILE_ATTRIBUTES)
    {
        return { RunResult::End::NotStarted, -1, request.file + " is not on this computer" };
    }

    const std::string extension = legacy::Paths::extension(request.file);
    if (extension == ".bat" || extension == ".cmd")
    {
        if (std::string why = BatchWrapper::refusal(request.args); !why.empty())
        {
            return { RunResult::End::NotStarted, -1, std::move(why) };
        }
    }

    const RunResult r = run(request);
    return r.end == RunResult::End::Unknown ? RunResult{ r.end, -1, "Windows cannot tell how it ended" } : r;
}

legacy::ProxySettings Win9xHost::proxies() const
{
    return SystemProxy::read();
}

bool Win9xHost::secure() const
{
    return NtWeb::there();
}

// Windows before Vista does not know the signatures of today, so programs are checked here.
bool Win9xHost::checksSigner(const InstallerSpec::Signer& signer, const std::string& extension) const
{
    return !signer.subject.empty() && (extension == ".exe" || NtSigner::there());
}

std::string Win9xHost::signerProblem(const std::string& file, const InstallerSpec::Signer& signer)
{
    constexpr int kVista = 6;
    const bool ours = legacy::Paths::extension(file) == ".exe" && !(NtSigner::there() && NtSystem::version() >= kVista);
    return ours ? legacy::Authenticode(*this, programFolder()).problem(file, signer.subject)
                : NtSigner::problem(file, signer.subject);
}

std::unique_ptr<legacy::Stream> Win9xHost::fetch(const legacy::Address& file, const std::optional<legacy::Proxy>& proxy,
                                                 Answer* answer, std::string* why)
{
    return NtWeb::fetch(file, proxy, kPatience, answer, why);
}

std::unique_ptr<legacy::Stream> Win9xHost::secured(std::unique_ptr<legacy::Stream> plain, const std::string& server,
                                                   std::string* why)
{
    m_tls.gather = &SystemRandom::gather;
    m_tls.clock = &SystemRandom::clock;
    return m_tls.over(std::move(plain), server, why);
}

RunResult Win9xHost::judge(const Ended& e, const RunRequest& request, bool trusted)
{
    if (!e.started)
    {
        return { RunResult::End::NotStarted, -1, e.error };
    }

    if (request.attended)
    {
        return { RunResult::End::Unknown, -1, {} };
    }

    if (!e.inTime)
    {
        return { RunResult::End::TimedOut, -1, {} };
    }

    return { trusted ? RunResult::End::Exited : RunResult::End::Unknown, int(e.code), {} };
}

RunResult Win9xHost::runProgram(const RunRequest& request)
{
    if (request.type == InstallerSpec::Type::Msi)
    {
        return judge(start("\"" + NtSystem::systemFile("msiexec.exe") + "\" /i \"" + request.file + "\" /qn /norestart",
                           request, false),
                     request, true);
    }

    const bool trusted = Win::is32Bit(request.file);
    std::string line = "\"" + request.file + "\"";

    for (const std::string& a : request.args)
    {
        line += " " + Win::quoted(a);
    }

    return judge(start(line, request, false), request, trusted);
}

// cmd.exe hands the script's exit code on. /s: only the outer quotes go. /d: nothing from the registry runs first.
RunResult Win9xHost::runCommandScript(const RunRequest& request)
{
    std::string line = "\"" + NtSystem::systemFile("cmd.exe") + "\" /d /s /c \"\"" + request.file + "\"";

    for (const std::string& a : request.args)
    {
        line += " " + a;
    }

    if (!request.output.empty())
    {
        line += " > \"" + request.output + "\" 2>&1";
    }

    return judge(start(line + "\"", request, !request.attended), request, true);
}

std::string Win9xHost::commandCom()
{
    char path[MAX_PATH];

    if (NtSystem::win31())
    { // DOS says where it is
        const DWORD n = GetEnvironmentVariableA("COMSPEC", path, sizeof path);
        return n > 0 && n < sizeof path ? std::string(path, n) : "C:\\COMMAND.COM";
    }

    return std::string(path, GetWindowsDirectoryA(path, sizeof path)) + "\\COMMAND.COM";
}

RunResult Win9xHost::runScript(const RunRequest& request)
{
    const auto failed = [](std::string why)
    {
        return RunResult{ RunResult::End::NotStarted, -1, std::move(why) };
    };

    const std::string folder = Win::shortPath(request.folder), script = Win::shortPath(request.file);

    if (folder.empty() || script.empty())
    {
        return failed(Win::error("The script has no short name"));
    }

    const std::string result = folder + "\\RESULT.TXT", wrapper = folder + "\\RUN.BAT";
    const std::string text = BatchWrapper::text(script, request.args, result);

    if (text.empty())
    {
        return failed("The script's arguments are too long for Windows 95");
    }

    std::string why;
    Win9xHost host;
    std::remove(result.c_str());

    if (Files::exists(host, result) || !Files::write(host, wrapper, text, &why))
    {
        return failed(why.empty() ? "Cannot remove " + result : why);
    }

    const std::string outer = folder + "\\OUTER.BAT";

    if (!request.output.empty() &&
        !Files::write(host, outer, BatchWrapper::printingTo(commandCom(), wrapper, Win::shortPath(request.output)),
                      &why))
    {
        return failed(why);
    }

    const Ended e =
        start(commandCom() + " /E:4096 /C " + (request.output.empty() ? wrapper : outer), request, !request.attended);

    if (!e.started)
    {
        return failed(e.error);
    }

    if (request.attended)
    {
        return { RunResult::End::Unknown, -1, {} };
    }

    if (!e.inTime)
    {
        return { RunResult::End::TimedOut, -1, {} };
    }

    const auto bytes = Files::read(host, result, 64, &why);
    const auto code = bytes ? BatchWrapper::exitCode(*bytes) : std::nullopt;
    std::remove(result.c_str());
    std::remove(wrapper.c_str());
    std::remove(outer.c_str());
    return code ? RunResult{ RunResult::End::Exited, *code, {} } : failed("The script did not reach its end");
}

} // namespace updraft::win9x
