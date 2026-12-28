// +--------------------------------------------------------------------------------------------------+
// | File:        WinProgram.h                                                                        |
// | Description: The program to start, as Windows' own form of path (Fs::utf8 gives forward slashes, |
// |              which CreateProcess does not take for the program it runs).                         |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Fs.h"
#include "updraft/base/Process.h"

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

#ifdef _WIN32
// The program to start, as Windows' own form of path (Fs::utf8 gives forward slashes, which CreateProcess does not take
// for the program it runs). A bare name is looked up here, not by CreateProcess: that one looks beside this program and
// in the current folder first, and for a setup in Downloads anybody may have put an sc.exe there.
class WinProgram
{
public:
    static std::string native(const std::string& program)
    {
        std::string found = program.find_first_of("/\\:") == std::string::npos
                                ? Process::windowsProgram(program, systemFolder(), variable(L"PATH"), &isFile)
                                : program;

        std::replace(found.begin(), found.end(), '/', '\\');
        return found;
    }

private:
    static std::string systemFolder()
    {
        wchar_t dir[MAX_PATH];
        const UINT n = GetSystemDirectoryW(dir, MAX_PATH);

        return n > 0 && n < MAX_PATH ? Fs::utf8(std::filesystem::path(std::wstring(dir, n))) : std::string();
    }

    static std::string variable(const wchar_t* name)
    {
        std::wstring text(32768, L'\0');

        text.resize(GetEnvironmentVariableW(name, text.data(), DWORD(text.size())));
        return Fs::utf8(std::filesystem::path(text));
    }

    static bool isFile(const std::string& path)
    {
        const DWORD fileAttributesW = GetFileAttributesW(Fs::path(path).c_str());

        return fileAttributesW != INVALID_FILE_ATTRIBUTES && !(fileAttributesW & FILE_ATTRIBUTE_DIRECTORY);
    }
};

#endif

} // namespace updraft::base
