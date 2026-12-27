#include "updraft/mac_apps/AppBundle.h"

#include "updraft/base/Fs.h"

#ifdef __APPLE__
#include <CoreFoundation/CoreFoundation.h>
#include <sys/xattr.h>
#endif

#include <filesystem>

namespace updraft::mac_apps
{

#ifndef __APPLE__

std::optional<AppBundle> AppBundle::read(const std::string&)
{
    return std::nullopt;
}

bool AppBundle::dropFinderNotes(const std::string&)
{
    return false;
}

#else

namespace
{

std::string textOf(CFDictionaryRef info, CFStringRef key)
{
    char text[1024] = {};
    const auto value = static_cast<CFStringRef>(CFDictionaryGetValue(info, key));
    const bool read = value && CFGetTypeID(value) == CFStringGetTypeID() &&
                      CFStringGetCString(value, text, sizeof text, kCFStringEncodingUTF8);
    return read ? std::string(text) : std::string();
}

} // namespace

std::optional<AppBundle> AppBundle::read(const std::string& app)
{
    const CFURLRef url = CFURLCreateFromFileSystemRepresentation(nullptr, reinterpret_cast<const UInt8*>(app.data()),
                                                                 CFIndex(app.size()), true);
    const CFDictionaryRef info =
        url ? CFBundleCopyInfoDictionaryForURL(url) : nullptr; // unlike a CFBundle, never an older answer

    if (url)
    {
        CFRelease(url);
    }

    if (!info)
    {
        return std::nullopt;
    }

    AppBundle bundle;
    bundle.identifier = textOf(info, kCFBundleIdentifierKey);
    bundle.name = textOf(info, CFSTR("CFBundleDisplayName"));

    if (bundle.name.empty())
    {
        bundle.name = textOf(info, kCFBundleNameKey);
    }

    bundle.version = textOf(info, CFSTR("CFBundleShortVersionString"));

    if (bundle.version.empty())
    {
        bundle.version = textOf(info, kCFBundleVersionKey);
    }

    const std::string program = textOf(info, kCFBundleExecutableKey);
    std::string icon = textOf(info, CFSTR("CFBundleIconFile"));
    CFRelease(info);

    if (bundle.identifier.empty())
    {
        return std::nullopt;
    }

    const std::string path = app + "/Contents/MacOS/" + program;
    if (!program.empty() && program.find('/') == std::string::npos && base::Fs::existsAny(path))
    {
        bundle.program = path;
    }

    if (!icon.empty() && !icon.ends_with(".icns"))
    {
        icon += ".icns";
    }

    const std::string picture = app + "/Contents/Resources/" + icon;
    if (!icon.empty() && icon.find('/') == std::string::npos && base::Fs::existsAny(picture))
    {
        bundle.picture = picture;
    }

    return bundle;
}

bool AppBundle::dropFinderNotes(const std::string& path)
{
    namespace fs = std::filesystem;
    const auto one = [](const fs::directory_entry& e)
    {
        std::error_code ec;
        const fs::file_status result = e.symlink_status(ec);
        if (ec || (!fs::is_symlink(result) && !fs::is_directory(result) && !fs::is_regular_file(result)))
        {
            return false;
        }

        for (const char* note : { XATTR_FINDERINFO_NAME, XATTR_RESOURCEFORK_NAME })
        {
            removexattr(e.path().c_str(), note, XATTR_NOFOLLOW);
        }

        return true;
    };

    std::error_code ec;

    if (!one(fs::directory_entry(base::Fs::path(path), ec)) || ec)
    {
        return false;
    }

    for (fs::recursive_directory_iterator it(base::Fs::path(path), ec), end; !ec && it != end; it.increment(ec))
    {
        if (!one(*it))
        {
            return false;
        }
    }

    return !ec;
}

#endif

} // namespace updraft::mac_apps
