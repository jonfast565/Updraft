#include "WindowsDisk.h"
#include "updraft/base/Place.h"
#include "WindowsSource.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Text.h"
#include "updraft/base/TrustedPath.h"

#include <windows.h>
#include <aclapi.h>
#include <sddl.h>
#include <filesystem>

namespace updraft::uds
{

using base::Place;

namespace
{

namespace fs = std::filesystem;
using base::Fs;

}

bool WindowsDisk::setMode(const std::string& path, int mode) const
{
    if (!Place::refusal(path).empty())
    {
        return false;
    }

    std::error_code ec;

    fs::permissions(Fs::path(path), fs::perms(mode) & fs::perms::all, fs::perm_options::replace, ec);
    return !ec;
}

bool WindowsDisk::makePath(const std::string& dir) const
{
    if (!Place::refusal(dir).empty())
    {
        return false;
    }

    std::error_code ec;

    fs::create_directories(Fs::path(dir), ec);
    return !ec;
}

bool WindowsDisk::removeEmptyDir(const std::string& dir) const
{
    std::error_code ec;

    return Place::refusal(dir).empty() && fs::remove(Fs::path(dir), ec) && !ec;
}

bool WindowsDisk::renameOver(const std::string& from, const std::string& to, std::string* err) const
{
    if (const std::string why = Place::refusal(from) + Place::refusal(to); !why.empty())
    {
        return fail(err, why);
    }

    std::error_code ec;

    fs::rename(Fs::path(from), Fs::path(to), ec);
    return !ec || fail(err, ec.message());
}

bool WindowsDisk::removeFileOrLink(const std::string& path) const
{
    if (!Place::refusal(path).empty() || (!Files::isLink(path) && !Files::isFile(path)))
    {
        return false;
    }

    std::error_code ec;

    return fs::remove(Fs::path(path), ec) && !ec;
}

bool WindowsDisk::copy(const std::string& from, const std::string& to, bool rootOwned, std::string* err) const
{
    if (const std::string why = Place::refusal(from) + Place::refusal(to); !why.empty())
    {
        return fail(err, why);
    }

    if (const std::string doubt = rootOwned ? WindowsSource(from).doubtAbout(from) : std::string(); !doubt.empty())
    {
        return fail(err, doubt);
    }

    if (!Files::ensureParent(to, err))
    {
        return false;
    }

    std::error_code ec;

    if (Files::existsAny(to))
    {
        fs::remove(Fs::path(to), ec);
    }

    fs::copy_file(Fs::path(from), Fs::path(to), fs::copy_options::overwrite_existing, ec);

    if (ec)
    {
        return fail(err, "cannot copy " + from + " to " + to + ": " + ec.message());
    }

    setMode(to, Files::modeOf(from));
    return true;
}

bool WindowsDisk::syncFile(const std::string& path, std::string* err) const
{
    // untested: lives behind the Windows build
    const HANDLE h = CreateFileW(Fs::path(path).c_str(), GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr,
                                 OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);

    if (h == INVALID_HANDLE_VALUE)
    {
        return fail(err, "cannot open " + path + " to sync it");
    }

    const bool ok = FlushFileBuffers(h) != 0;

    CloseHandle(h);
    return ok || fail(err, "cannot sync " + path);
}

std::vector<std::string> WindowsDisk::list(const std::string& dir, bool* ok) const
{
    std::vector<std::string> names;
    std::error_code ec;

    for (fs::directory_iterator it(Fs::path(dir), ec), end; !ec && it != end; it.increment(ec))
    {
        names.push_back(Fs::utf8(it->path().filename()));
    }

    *ok = !ec;

    return names;
}

bool WindowsDisk::onlyParkedFiles(const std::string& dir) const
{
    std::error_code ec;

    for (std::filesystem::recursive_directory_iterator it(Fs::path(dir), ec), end; !ec && it != end; it.increment(ec))
    {
        if (!it->is_directory(ec) && Fs::utf8(it->path().filename()).find(".updraft-old-") == std::string::npos)
        {
            return false;
        }
    }

    return !ec;
}

bool WindowsDisk::deleteAtReboot(const std::string& path) const
{
    return MoveFileExW(Fs::path(path).make_preferred().c_str(), nullptr, MOVEFILE_DELAY_UNTIL_REBOOT) != 0;
}

std::string WindowsDisk::readLink(const std::string& path) const
{
    std::error_code ec;
    const fs::path result = fs::read_symlink(Fs::path(path), ec);

    return ec ? std::string() : Fs::utf8(result);
}

bool WindowsDisk::makeSymlink(const std::string& target, const std::string& linkPath, std::string* err) const
{
    (void)target;
    (void)linkPath;
    return fail(err, "symlinks are not supported on this platform");
}

bool WindowsDisk::rightsOf(const std::string& path, Files::Rights* out, std::string* err) const
{
    constexpr SECURITY_INFORMATION kWhat = OWNER_SECURITY_INFORMATION | DACL_SECURITY_INFORMATION;
    PSECURITY_DESCRIPTOR sd = nullptr;
    LPWSTR text = nullptr;
    std::wstring name = Fs::path(path).wstring();
    const bool read = GetNamedSecurityInfoW(name.data(), SE_FILE_OBJECT, kWhat, nullptr, nullptr, nullptr, nullptr,
                                            &sd) == ERROR_SUCCESS &&
                      ConvertSecurityDescriptorToStringSecurityDescriptorW(sd, SDDL_REVISION_1, kWhat, &text, nullptr);

    if (read)
    {
        out->label = base::Text::fromWide(text);
    }

    if (text)
    {
        LocalFree(text);
    }

    if (sd)
    {
        LocalFree(sd);
    }

    out->mode = Files::modeOf(path);
    return read || fail(err, "cannot read the rights of " + path);
}

bool WindowsDisk::shareFolder(const std::string& dir, std::string* err) const
{
    return base::TrustedPath::shareReadOnly(dir, err);
}

bool WindowsDisk::removeFolder(const std::string& dir, std::string* err) const
{
    if (const std::string why = Place::refusal(dir); !why.empty())
    {
        return fail(err, why);
    }

    std::error_code ec;

    fs::remove_all(Fs::path(dir), ec);
    return true; // whoever asked looks at what is left
}

std::unique_ptr<FileSource> WindowsDisk::source(const std::string& path) const
{
    return std::make_unique<WindowsSource>(path);
}

} // namespace updraft::uds
