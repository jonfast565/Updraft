// +--------------------------------------------------------------------------------------------------+
// | File:        DiskImage.h                                                                         |
// | Description: A Mac disk image, opened read-only and out of sight in a folder of the caller's.    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-29                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Process.h"
#include "updraft/mac_apps/Export.h"

#include <string>
#include <vector>

namespace updraft::mac_apps
{

// A Mac disk image, opened read-only and out of sight in a folder of the caller's.
class UPDRAFT_MAC_APPS_EXPORT DiskImage
{
public:
    // `mount` is made when the image is opened and is gone once it is closed; it may be left over from a run that was
    // cut off.
    explicit DiskImage(std::string mount)
        : m_mount(std::move(mount))
    {}

    // Whether a file says it is one, without opening it (the compressed kind everybody publishes).
    static bool looksLikeOne(const std::string& file);
    static bool encrypted(const std::string& file);

    // "" or why not. Nobody is asked for a password or to agree to a licence, so an image that wants either is refused.
    std::string open(const std::string& image, const base::Process::Options& limits = {});
    bool close() const; // true when nothing is there any more
    // Names at the top of it: applications (a folder with an Info.plist) or installer packages; "" in *why, or why it
    // cannot be read.
    std::vector<std::string> applications(std::string* why) const;
    std::vector<std::string> packages(std::string* why) const;

    const std::string& folder() const { return m_mount; }

    // Writes a compressed image holding a copy of `app` and a link to the applications folder; of any other folder
    // without the link.
    // "" or why not. `work` is
    // an empty folder.
    static std::string make(const std::string& app, const std::string& image, const std::string& work,
                            const base::Process::Options& limits = {});

private:
    std::vector<std::string> named(const char* ending, bool folder, std::string* why) const;
    bool mounted() const;

    std::string m_mount;
};

} // namespace updraft::mac_apps
