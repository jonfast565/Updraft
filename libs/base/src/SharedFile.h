// +--------------------------------------------------------------------------------------------------+
// | File:        SharedFile.h                                                                        |
// | Description: Windows refuses to replace or delete a file another program has open unless it      |
// |              opened the file with FILE_SHARE_DELETE, which the C++ streams do not: readers here  |
// |              share it, and a replace waits a moment for other readers (a scanner).               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <cctype>
#include <filesystem>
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
// Windows refuses to replace or delete a file another program has open unless it opened the file with
// FILE_SHARE_DELETE, which the C++ streams do not: readers here share it, and a replace waits a moment for other
// readers (a scanner).
class SharedFile
{
public:
    // Up to `max` bytes, then false: `tooLarge` says which.
    static bool read(const fs::path& p, std::size_t max, std::string* data, bool* tooLarge);

    static void replace(const fs::path& from, const fs::path& to, std::error_code& ec);
};

#endif

} // namespace updraft::base
