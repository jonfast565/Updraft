#include "WindowsFiles.h"
#include "../SharedFile.h"
#include "updraft/base/Fs.h"

#include <windows.h>

namespace updraft::base
{

// Forward slashes on Windows too (the generic form): one spelling of a path across the platforms, as Qt gave.
// Names come from the network, from packages and from disks. The standard library throws on Windows for one that is not
// Unicode; here what cannot be read becomes U+FFFD, a name that no such file has.
std::filesystem::path WindowsFiles::path(const std::string& utf8) const
{
    const int n = MultiByteToWideChar(CP_UTF8, 0, utf8.data(), int(utf8.size()), nullptr, 0);
    std::wstring wide(std::size_t(n), L'\0');

    MultiByteToWideChar(CP_UTF8, 0, utf8.data(), int(utf8.size()), wide.data(), n);
    return std::filesystem::path(wide);
}

std::string WindowsFiles::utf8(const std::filesystem::path& p) const
{
    const std::wstring wide = p.generic_wstring();
    const int n = WideCharToMultiByte(CP_UTF8, 0, wide.data(), int(wide.size()), nullptr, 0, nullptr, nullptr);
    std::string utf8(std::size_t(n), '\0');

    WideCharToMultiByte(CP_UTF8, 0, wide.data(), int(wide.size()), utf8.data(), n, nullptr, nullptr);
    return utf8;
}

std::optional<std::string> WindowsFiles::read(const std::string& path, std::size_t maxBytes, std::string* err) const
{
    std::string shared;
    bool tooLarge = false;

    if (SharedFile::read(Fs::path(path), maxBytes, &shared, &tooLarge))
    {
        return shared;
    }

    if (tooLarge)
    {
        Fs::fail(err, path + " is larger than " + std::to_string(maxBytes) + " bytes");
        return std::nullopt;
    }

    Fs::fail(err, "cannot open " + path);
    return std::nullopt;
}

std::optional<std::string> WindowsFiles::readRegular(const std::string& path, std::size_t maxBytes,
                                                     std::string* err) const
{
    return read(path, maxBytes, err); // no pipe has a name among files
}

std::optional<std::string> WindowsFiles::readPrefix(const std::string& path, std::size_t n) const
{
    std::string shared;
    bool tooLarge = false;
    if (SharedFile::read(Fs::path(path), n, &shared, &tooLarge) || tooLarge)
    {
        return shared.substr(0, n);
    }

    return std::nullopt;
}

void WindowsFiles::replace(const std::filesystem::path& from, const std::filesystem::path& to,
                           std::error_code& ec) const
{
    SharedFile::replace(from, to, ec);
}

} // namespace updraft::base
