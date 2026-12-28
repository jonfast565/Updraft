// +--------------------------------------------------------------------------------------------------+
// | File:        TestChild.h                                                                         |
// | Description: The child program of process tests: its arguments make it print, flood, echo, wait  |
// |              or crash.                                                                           |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <string>
#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#include <windows.h>
#endif

#ifndef _WIN32
extern char** environ;
#endif
class TestChild
{
public:
    static int run(int argc, char** argv);

private:
    // -1: go on; otherwise the exit code
    static int step(const std::string& a);

    static int write(std::FILE* f, std::string text);

    static int zeros(long long n);

    static int flood();

    static int cat();

    static std::string cwd()
    {
        const std::u8string u8string = std::filesystem::current_path().generic_u8string();

        return std::string(u8string.begin(), u8string.end());
    }

    static int env();

    static int crash();
};
