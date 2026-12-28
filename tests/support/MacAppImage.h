// +--------------------------------------------------------------------------------------------------+
// | File:        MacAppImage.h                                                                       |
// | Description: Makes a disk image with a small sealed Mac app in it, which holds a link as the     |
// |              frameworks in real ones do.                                                         |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "support/TestUtil.h"
#include "updraft/base/Fs.h"
#include "updraft/mac_apps/CodeSign.h"
#include "updraft/mac_apps/DiskImage.h"
#include "updraft/uds/Files.h"

#include <string>

namespace updraft::test
{

// Makes a disk image with a small sealed Mac app in it, which holds a link as the frameworks in real ones do.
class MacAppImage
{
public:
    // Why it couldn't be made; empty when it is there.
    static std::string make(const std::string& app, const std::string& id, const std::string& version,
                            const std::string& image)
    {
        const std::string work = image + ".work";
        const std::string at = work + "/" + app + "/Contents";
        std::string why;

        if (!writeFile(at + "/MacOS/run", "#!/bin/sh\necho " + version + "\n") ||
            !uds::Files::setMode(at + "/MacOS/run", 0755) || !writeFile(at + "/Resources/real.txt", version) ||
            !writeFile(at + "/Info.plist", plist(id, version)) ||
            !uds::Files::makeSymlink("real.txt", at + "/Resources/link.txt", &why) ||
            !base::Fs::makeDirs(work + "/w", &why))
        {
            return "cannot make " + app + ": " + why;
        }

        why = mac_apps::CodeSign::seal(work + "/" + app);
        return why.empty() ? mac_apps::DiskImage::make(work + "/" + app, image, work + "/w") : why;
    }

private:
    static std::string plist(const std::string& id, const std::string& version)
    {
        return "<?xml version=\"1.0\"?><plist version=\"1.0\"><dict><key>CFBundleIdentifier</key><string>" + id +
               "</string><key>CFBundleName</key><string>Test</string><key>CFBundleExecutable</key><string>run</string>"
               "<key>CFBundlePackageType</key><string>APPL</string><key>CFBundleShortVersionString</key><string>" +
               version + "</string></dict></plist>";
    }
};

} // namespace updraft::test
