#include "SharedFile.h"

#include <cctype>
#include <chrono>
#include <filesystem>
#include <thread>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <aclapi.h>
#else
#include <cerrno>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif
#include <string>

namespace fs = std::filesystem;

namespace updraft::base
{

#ifdef _WIN32
bool SharedFile::read(const fs::path& p, std::size_t max, std::string* data, bool* tooLarge)
{
    HANDLE handle = CreateFileW(p.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                                nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);

    if (handle == INVALID_HANDLE_VALUE)
    {
        return false;
    }

    char buf[65536];
    DWORD got = 0;
    bool ok = true;

    while ((ok = ReadFile(handle, buf, sizeof buf, &got, nullptr) != 0) && got > 0)
    {
        data->append(buf, got);

        if (data->size() > max)
        {
            *tooLarge = true;

            ok = false;
            break;
        }
    }

    CloseHandle(handle);
    return ok;
}

void SharedFile::replace(const fs::path& from, const fs::path& to, std::error_code& ec)
{
    for (int tries = 0; tries < 50; ++tries)
    {
        fs::rename(from, to, ec);

        if (!ec || ec.value() != ERROR_ACCESS_DENIED && ec.value() != ERROR_SHARING_VIOLATION)
        {
            return;
        }

        std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }
}

#endif

} // namespace updraft::base
