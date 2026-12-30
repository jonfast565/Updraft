#include "updraft/base/Process.h"

#include "Detached.h"
#include "PosixChild.h"
#include "updraft/base/Environment.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Text.h"
#include "WinChild.h"
#include "WinSuspender.h"

#include <algorithm>
#include <cstdlib>
#include <filesystem>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <shellapi.h>
#else
#include <cerrno>
#include <csignal>
#include <climits>
#include <cstring>
#include <fcntl.h>
#include <poll.h>
#include <spawn.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>
#ifdef __APPLE__
#include <mach-o/dyld.h>
#endif
#if !(defined(__APPLE__)) && (defined(__HAIKU__))
#include <FindDirectory.h>
#include <image.h>
#endif
#endif

namespace updraft::base
{

bool Process::isExecutableFile(const std::filesystem::path& p)
{
    std::error_code ec;

    if (!std::filesystem::is_regular_file(p, ec))
    {
        return false;
    }

#ifdef _WIN32
    return Fs::ownerCanExecute(p, std::filesystem::status(p, ec));
#else
    return ::access(p.c_str(), X_OK) == 0;
#endif
}

// The names a program may be found under: on Windows a bare "cmd" is cmd.exe (or .com, .bat, .cmd), as CreateProcess
// and the shell find it.
std::vector<std::filesystem::path> Process::candidates(const std::filesystem::path& p)
{
#ifdef _WIN32
    if (p.has_extension())
    {
        return { p };
    }

    std::vector<std::filesystem::path> out;

    for (const char* ext : { ".exe", ".com", ".bat", ".cmd" })
    {
        out.push_back(std::filesystem::path(p).concat(ext));
    }

    return out;
#else
    return { p };
#endif
}

bool Process::startDetached(const std::string& program, const std::vector<std::string>& args,
                            const std::string& workingDir, std::string* err)
{
    return Detached::start(program, args, workingDir, nullptr, {}, err);
}

bool Process::startDetached(const std::string& program, const std::vector<std::string>& args,
                            const std::string& workingDir, const Environment& env, std::string* err)
{
    return Detached::start(program, args, workingDir, &env, {}, err);
}

bool Process::startDetached(const std::string& program, const std::vector<std::string>& args,
                            const std::string& workingDir, const Environment& env, const std::string& logFile,
                            std::string* err)
{
    return Detached::start(program, args, workingDir, &env, logFile, err);
}

Process::Outcome Process::run(const std::string& program, const std::vector<std::string>& args, const Options& options)
{
#ifdef _WIN32
    if (!options.input.empty())
    {
        Outcome none;
        none.error = "cannot start " + program + ": it can't be given an input here";

        return none;
    }

    return WinChild(options).run(program, args);
#else
    return PosixChild(options).run(program, args);
#endif
}

std::vector<std::string> Process::splitCommand(std::string_view command)
{
    return Text::splitCommand(command);
}

std::string Process::windowsProgram(const std::string& name, const std::string& systemFolder, const std::string& path,
                                    const std::function<bool(const std::string&)>& isFile)
{
    if (name.empty() || systemFolder.empty())
    {
        return {};
    }

    const std::string windows = Text::replaceAll(systemFolder, "\\", "/");
    const std::string root = windows.substr(0, windows.rfind('/'));
    std::vector<std::string> folders{ windows, root, windows + "/Wbem", windows + "/WindowsPowerShell/v1.0" };

    for (const std::string& dir : Text::split(Text::replaceAll(path, "\\", "/"), ';'))
    {
        if (dir.size() > 2 && ((dir[1] == ':' && dir[2] == '/') || dir.starts_with("//")))
        {
            folders.push_back(dir); // "." and "bin" would be the current folder's
        }
    }

    const bool complete = name.rfind('.') != std::string::npos;
    std::vector<std::string> endings{ ".exe", ".com", ".bat", ".cmd" };

    if (complete)
    {
        endings.insert(endings.begin(), "");
    }

    for (const std::string& dir : folders)
    {
        if (const std::string file = firstWithEnding(dir + (dir.ends_with('/') ? "" : "/") + name, endings, isFile);
            !file.empty())
        {
            return file;
        }
    }

    return {};
}

std::string Process::firstWithEnding(const std::string& path, const std::vector<std::string>& endings,
                                     const std::function<bool(const std::string&)>& isFile)
{
    for (const std::string& ending : endings)
    {
        if (const std::string file = path + ending; isFile(file))
        {
            return file;
        }
    }

    return {};
}

std::string Process::firstExecutable(const std::filesystem::path& given)
{
    for (const auto& candidate : candidates(given))
    {
        if (isExecutableFile(candidate))
        {
            return Fs::utf8(candidate);
        }
    }

    return {};
}

std::string Process::findExecutable(const std::string& name)
{
    if (name.empty())
    {
        return {};
    }

    const std::filesystem::path given = Fs::path(name);

    if (given.has_parent_path())
    {
        return firstExecutable(given);
    }

    const char* path = std::getenv("PATH");
#ifdef _WIN32
    const char sep = ';';
#else
    const char sep = ':';
#endif

    for (const std::string& dir : Text::split(path ? path : "", sep))
    {
        if (!Fs::path(dir).is_absolute())
        {
            continue; // "" and "." would be the current folder, where anybody may have put it
        }

        if (const std::string found = firstExecutable(Fs::path(dir) / given); !found.empty())
        {
            return found;
        }
    }

    return {};
}

std::string Process::executableDir()
{
    const std::string exe = executablePath();

    return exe.empty() ? std::string() : Fs::utf8(Fs::path(exe).parent_path());
}

// The quoting CommandLineToArgvW undoes.
std::string Process::windowsCommandLine(const std::vector<std::string>& args)
{
    std::string line;

    for (std::size_t i = 0; i < args.size(); ++i)
    {
        if (i > 0)
        {
            line += ' ';
        }

        line += windowsArgument(args[i]);
    }

    return line;
}

std::string Process::windowsArgument(const std::string& argument)
{
    if (!argument.empty() && argument.find_first_of(" \t\n\v\"") == std::string::npos)
    {
        return argument;
    }

    std::string text = "\"";
    std::size_t slashes = 0;

    for (const char ch : argument)
    {
        if (ch == '\\')
        {
            ++slashes;
            continue;
        }

        text.append(ch == '"' ? slashes * 2 + 1 : slashes, '\\');
        slashes = 0;
        text += ch;
    }

    text.append(slashes * 2, '\\'); // before the closing quote, backslashes must be doubled
    return text + "\"";
}

std::vector<std::string> Process::arguments(int argc, char** argv)
{
#if defined(_WIN32)
    (void)argc;
    (void)argv;

    int n = 0;
    LPWSTR* argvW = CommandLineToArgvW(GetCommandLineW(), &n);
    std::vector<std::string> out;

    for (int i = 1; argvW && i < n; ++i)
    {
        out.push_back(Text::fromWide(argvW[i]));
    }

    if (argvW)
    {
        LocalFree(argvW);
    }

    return out;
#else
    return std::vector<std::string>(argv + std::min(argc, 1), argv + argc);
#endif
}

std::int64_t Process::currentPid()
{
#ifdef _WIN32
    return std::int64_t(GetCurrentProcessId());
#else
    return std::int64_t(::getpid());
#endif
}

bool Process::canPause()
{
#ifdef _WIN32
    return WinSuspender::available();
#else
    return true;
#endif
}

bool Process::isAlive(std::int64_t pid)
{
    if (pid <= 0)
    {
        return false;
    }

#ifdef _WIN32
    HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, DWORD(pid));

    if (!h)
    {
        return false;
    }

    DWORD code = 0;
    const bool alive = GetExitCodeProcess(h, &code) && code == STILL_ACTIVE;

    CloseHandle(h);
    return alive;
#else
    return ::kill(pid_t(pid), 0) == 0 || errno == EPERM;
#endif
}

std::string Process::executablePath()
{
    std::error_code ec;
#if defined(_WIN32)
    wchar_t buf[32768];
    const DWORD n = GetModuleFileNameW(nullptr, buf, DWORD(std::size(buf)));

    if (n == 0 || n >= std::size(buf))
    {
        return {};
    }

    const std::filesystem::path exe(std::wstring(buf, n));
#elif defined(__APPLE__)
    std::uint32_t size = 0;

    _NSGetExecutablePath(nullptr, &size);

    std::string buf(size, '\0');

    if (_NSGetExecutablePath(buf.data(), &size) != 0)
    {
        return {};
    }

    const std::filesystem::path exe(buf.c_str());
#elif defined(__HAIKU__)
    char buf[B_PATH_NAME_LENGTH];

    if (find_path(B_APP_IMAGE_SYMBOL, B_FIND_PATH_IMAGE_PATH, nullptr, buf, sizeof buf) != B_OK)
    {
        return {};
    }

    const std::filesystem::path exe(buf);
#else
    const std::filesystem::path exe("/proc/self/exe");
#endif
    const std::filesystem::path real = std::filesystem::canonical(exe, ec);

    if (ec)
    {
        return {};
    }

    return Fs::utf8(real);
}

} // namespace updraft::base
