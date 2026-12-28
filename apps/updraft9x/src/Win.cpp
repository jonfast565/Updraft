#include "Win.h"

#include <cstdio>
#include <cstring>
#include <fcntl.h>
#include <io.h>
#include <windows.h>
#include <cstddef>
#include <cstdio>

namespace updraft::win9x
{

std::string Win::quoted(const std::string& a)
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

bool Win::is32Bit(const std::string& file)
{
    char head[64] = {};
    char mark[4] = {};
    std::FILE* otherFile = std::fopen(file.c_str(), "rb");

    if (!otherFile)
    {
        return false;
    }

    long at = 0;
    const bool read = std::fread(head, 1, sizeof head, otherFile) == sizeof head && std::memcmp(head, "MZ", 2) == 0 &&
                      (std::memcpy(&at, head + 60, 4), at > 0) && std::fseek(otherFile, at, SEEK_SET) == 0 &&
                      std::fread(mark, 1, 4, otherFile) == 4;

    std::fclose(otherFile);
    return read && std::memcmp(mark, "PE\0\0", 4) == 0;
}

bool Win::makeFolder(const std::string& path)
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

} // namespace updraft::win9x
