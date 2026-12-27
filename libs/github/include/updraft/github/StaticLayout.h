// +--------------------------------------------------------------------------------------------------+
// | File:        StaticLayout.h                                                                      |
// | Description: The static layout, the same for the publisher (updraftctl release create --to dir:) |
// |              and the agent: <base>/<policy_path> channels.json and channels.json.sig             |
// |              <base>/releases/<product>/<tag>/index.json {"tag":..., "published":...,             |
// |              "assets":[{"name":..., "size":...}]} <base>/releases/<product>/<tag>/<asset>        |
// |              manifest.json, manifest.json.sig, packages, deltas index.json is not signed: it     |
// |              only lists names.                                                                   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/github/Export.h"

#include <cstdint>
#include <map>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace updraft
{

// The static layout, the same for the publisher (updraftctl release create --to dir:) and the agent:
//   <base>/<policy_path>                               channels.json and channels.json.sig
//   <base>/releases/<product>/<tag>/index.json         {"tag":..., "published":..., "assets":[{"name":...,
//   "size":...}]}
//   <base>/releases/<product>/<tag>/<asset>            manifest.json, manifest.json.sig, packages, deltas
// index.json is not signed: it only lists names. Asset URLs are always built from the base and a checked name.
class UPDRAFT_GITHUB_EXPORT StaticLayout
{
public:
    // A product, tag or asset name: 1..200 UTF-16 units of valid UTF-8; no '/', '\\', "..", '?', '#', '%' or control
    // characters, and not ".".
    static bool validSegment(std::string_view s);
    static std::string releaseDir(const std::string& product, const std::string& tag); // "releases/<product>/<tag>"
    // `base` (an http(s) or file URL; its query and fragment are dropped) + the release folder + `name`, each segment
    // percent-encoded. Empty when `base` is not a URL.
    static std::string assetUrl(const std::string& base, const std::string& product, const std::string& tag,
                                const std::string& name);
    // `relative` (already checked: no "..", no leading '/') under `base`, percent-encoded like assetUrl.
    static std::string under(const std::string& base, const std::string& relative);
    static std::string indexJson(const std::string& tag,
                                 const std::vector<std::pair<std::string, std::int64_t>>& assets);
    enum class Take
    {
        Copy,
        Move
    }; // Move: from the same disk
    // Copies `files` (asset name -> local file) into <root>/releases/<product>/<tag>/ and writes its index.json, adding
    // to what is there (an existing asset is replaced).
    static bool writeRelease(const std::string& root, const std::string& product, const std::string& tag,
                             const std::map<std::string, std::string>& files, std::string* error,
                             Take take = Take::Copy);
    // Path characters that stay as they are; everything else (spaces, non-ASCII bytes) becomes %XX.
    static std::string encodeSegment(std::string_view s);

private:
    static std::map<std::string, std::int64_t> listedIn(const std::string& dir); // its index, of what is still there
};

} // namespace updraft
