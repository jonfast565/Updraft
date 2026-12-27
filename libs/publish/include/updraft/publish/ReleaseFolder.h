// +--------------------------------------------------------------------------------------------------+
// | File:        ReleaseFolder.h                                                                     |
// | Description: Signed releases in an update folder, laid out as agents read it                     |
// |              (github/StaticLayout.h).                                                            |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Result.h"
#include "updraft/publish/BuiltManifest.h"
#include "updraft/publish/Export.h"
#include "updraft/publish/ManifestInput.h"

#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

namespace updraft::publish
{

// Signed releases in an update folder, laid out as agents read it (github/StaticLayout.h).
class UPDRAFT_PUBLISH_EXPORT ReleaseFolder
{
public:
    // Puts `files` in place first and the manifest last, so an agent never sees a release before its files are there.
    static bool write(const std::string& root, const std::string& tag, const BuiltManifest& built,
                      const std::vector<std::string>& files, std::string* why);

    // Builds, signs and writes a release from `in`, which names its product and version. When that version is in the
    // folder already, signed with the same key, for other systems only, it now covers all of them. A system it has
    // already is refused: agents that have the version would never see the change. The folder of the release, relative
    // to nothing.
    static base::Result<std::string> add(const std::string& root, ManifestInput in, std::string_view secretKey);

    // The manifests in the folder that `wanted` takes, as many as there is room for; `leftOut` counts the others it
    // takes.
    struct SignedManifest
    {
        std::string json;
        std::string signature;
    };

    struct Room
    {
        std::size_t count;
        std::size_t bytes;
    };

    using Wanted = std::function<bool(const std::string& json, const std::string& signature)>;
    static std::vector<SignedManifest> manifests(const std::string& root, const Wanted& wanted, Room room,
                                                 std::int64_t* leftOut);

private:
    static base::Error refused(std::string why);
};

} // namespace updraft::publish
