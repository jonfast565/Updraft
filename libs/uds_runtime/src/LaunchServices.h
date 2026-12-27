// +--------------------------------------------------------------------------------------------------+
// | File:        LaunchServices.h                                                                    |
// | Description: macOS LaunchServices: which app opens files with an extension.                      |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"

#include <string>

namespace updraft::uds
{

// macOS LaunchServices: which app opens files with an extension. `root` empty = the real system (macOS builds
// only); otherwise a sandbox stand-in, <root>/launchservices.json ({"registered":[app paths], "defaults":{".ext":
// bundle id}}).
class LaunchServices
{
public:
    static bool registerApp(const std::string& root, const std::string& appPath, std::string* err);
    static std::string defaultHandler(const std::string& root,
                                      const std::string& ext); // bundle id; "" when none or unknown
    // *pending: macOS asked the user to confirm the change (macOS 12+ does for some types) and they have not answered
    // yet; it takes effect if they confirm. Not an error.
    static bool setDefaultHandler(const std::string& root, const std::string& ext, const std::string& bundleId,
                                  std::string* err, bool* pending = nullptr);
    // Undo action that puts `previous` back as the handler (nothing to do when there was none: removing the app is
    // enough).
    static base::Json undoDefault(const std::string& root, const std::string& ext, const std::string& previous);
    static std::string applyUndo(const base::Json& action);

private:
    static std::string standIn(const std::string& root);
    static bool load(const std::string& root, base::Json* out, std::string* err);
    static bool save(const std::string& root, const base::Json& o, std::string* err);

    // PlatformMac.mm; elsewhere they fail with an explanation
    static bool nativeRegister(const std::string& appPath, std::string* err);
    static std::string nativeDefault(const std::string& ext);
    static bool nativeSetDefault(const std::string& ext, const std::string& bundleId, std::string* err, bool* pending);

    // PlatformMac.mm only
    static bool withoutAnswer(const std::string& ext, const std::string& bundleId, std::string* err, bool* pending);
};

} // namespace updraft::uds
