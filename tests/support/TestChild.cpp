// updraft-testchild: a child program that behaves the same on every platform, for the suites that test starting
// programs (base::Process and what is built on it). Each argument is one step, run in order:
//   out:TEXT  err:TEXT   TEXT on stdout or stderr (no newline; \n in TEXT is a newline)
//   zeros:N              N zero bytes on stdout
//   flood                "x" lines on stdout until stopped
//   cat                  stdin to stdout
//   env                  the environment, sorted, one NAME=VALUE line each (left out: what Windows adds itself, its
//                        hidden "=C:" entries and, on Arm, PROCESSOR_ARCHITECTURE)
//   pwd                  the working folder, with '/' separators
//   cwdto:FILE           the working folder into FILE
//   sleep:MS             wait MS milliseconds
//   exit:N               stop with exit code N
//   crash                stop as a crash would (an access violation on Windows, SIGKILL elsewhere)
#include <algorithm>
#include <chrono>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#include <windows.h>
#else
extern char** environ;
#endif

class TestChild
{
public:
    static int run(int argc, char** argv)
    {
#ifdef _WIN32
        _setmode(_fileno(stdout), _O_BINARY); // bytes as written: no \r added
        _setmode(_fileno(stderr), _O_BINARY);
        _setmode(_fileno(stdin), _O_BINARY);
#endif

        for (int i = 1; i < argc; ++i)
        {
            if (const int code = step(argv[i]); code >= 0)
            {
                return code;
            }
        }

        return 0;
    }

private:
    // -1: go on; otherwise the exit code
    static int step(const std::string& a)
    {
        const std::size_t colon = a.find(':');
        const std::string verb = a.substr(0, colon),
                          arg = colon == std::string::npos ? std::string() : a.substr(colon + 1);

        if (verb == "out")
        {
            return write(stdout, arg);
        }

        if (verb == "err")
        {
            return write(stderr, arg);
        }

        if (verb == "zeros")
        {
            return zeros(std::stoll(arg));
        }

        if (verb == "flood")
        {
            return flood();
        }

        if (verb == "cat")
        {
            return cat();
        }

        if (verb == "env")
        {
            return env();
        }

        if (verb == "pwd")
        {
            return write(stdout, cwd() + "\\n");
        }

        if (verb == "cwdto")
        {
            return (std::ofstream(arg, std::ios::binary) << cwd()) ? -1 : 2;
        }

        if (verb == "sleep")
        {
            return std::this_thread::sleep_for(std::chrono::milliseconds(std::stoll(arg))), -1;
        }

        if (verb == "exit")
        {
            return std::stoi(arg);
        }

        if (verb == "crash")
        {
            return crash();
        }

        std::fprintf(stderr, "updraft-testchild: unknown step %s\n", a.c_str());
        return 125;
    }

    static int write(std::FILE* f, std::string text)
    {
        for (std::size_t p = 0; (p = text.find("\\n", p)) != std::string::npos;)
        {
            text.replace(p, 2, "\n");
        }

        std::fwrite(text.data(), 1, text.size(), f);
        std::fflush(f);
        return -1;
    }

    static int zeros(long long n)
    {
        const std::string block(64 * 1024, '\0');
        for (; n > 0; n -= static_cast<long long>(block.size()))
        {
            std::fwrite(block.data(), 1, std::size_t(std::min<long long>(n, static_cast<long long>(block.size()))),
                        stdout);
        }

        std::fflush(stdout);
        return -1;
    }

    static int flood()
    {
        for (;;)
        {
            if (std::fputs("xxxxxxxxxxxxxxxxxxxxxxxx\n", stdout) < 0)
            {
                return 1;
            }
        }
    }

    static int cat()
    {
        char buf[4096];
        for (std::size_t n; (n = std::fread(buf, 1, sizeof buf, stdin)) > 0;)
        {
            std::fwrite(buf, 1, n, stdout);
        }

        std::fflush(stdout);
        return -1;
    }

    static std::string cwd()
    {
        const std::u8string s = std::filesystem::current_path().generic_u8string();
        return std::string(s.begin(), s.end());
    }

    static int env()
    {
        std::vector<std::string> lines;
#ifdef _WIN32
        wchar_t* block = GetEnvironmentStringsW();

        for (const wchar_t* p = block; p && *p; p += wcslen(p) + 1)
        {
            if (*p == L'=' || std::wstring_view(p).starts_with(L"PROCESSOR_ARCHITECTURE="))
            {
                continue;
            }

            const std::u8string s = std::filesystem::path(p).u8string();
            lines.emplace_back(s.begin(), s.end());
        }

        FreeEnvironmentStringsW(block);
#else
        for (char** e = environ; e && *e; ++e)
        {
            lines.emplace_back(*e);
        }
#endif

        std::sort(lines.begin(), lines.end());

        for (const std::string& l : lines)
        {
            std::printf("%s\n", l.c_str());
        }

        std::fflush(stdout);
        return -1;
    }

    static int crash()
    {
#ifdef _WIN32
        SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX); // no Windows Error Reporting dialog
        RaiseException(EXCEPTION_ACCESS_VIOLATION, EXCEPTION_NONCONTINUABLE, 0, nullptr);
#else
        std::raise(SIGKILL);
#endif
        return 1;
    }
};

int main(int argc, char** argv)
{
    return TestChild::run(argc, argv);
}
