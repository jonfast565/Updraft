#include "FileVersion.h"

#include "SystemDll.h"

#include <memory>

namespace updraft::win9x
{

std::string FileVersion::of(const std::string& file)
{
    const auto measure = SystemDll::find<decltype(::GetFileVersionInfoSizeA)>("version.dll", "GetFileVersionInfoSizeA");
    const auto read = SystemDll::find<decltype(::GetFileVersionInfoA)>("version.dll", "GetFileVersionInfoA");
    const auto ask = SystemDll::find<decltype(::VerQueryValueA)>("version.dll", "VerQueryValueA");

    if (GetFileAttributesA(file.c_str()) == INVALID_FILE_ATTRIBUTES || !measure || !read || !ask)
    {
        return {};
    }

    DWORD none = 0;
    const DWORD size = measure(file.c_str(), &none);
    const auto all = std::make_unique<char[]>(size + 1);
    char root[] = "\\";
    void* found = nullptr;

    UINT length = 0;
    if (size == 0 || !read(file.c_str(), 0, size, all.get()) || !ask(all.get(), root, &found, &length) ||
        length < sizeof(VS_FIXEDFILEINFO))
    {
        return {};
    }

    const auto* info = static_cast<const VS_FIXEDFILEINFO*>(found);

    return std::to_string(HIWORD(info->dwFileVersionMS)) + "." + std::to_string(LOWORD(info->dwFileVersionMS)) + "." +
           std::to_string(HIWORD(info->dwFileVersionLS));
}

} // namespace updraft::win9x
