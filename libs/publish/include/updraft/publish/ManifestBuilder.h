#pragma once
#include "updraft/base/Json.h"
#include "updraft/base/Result.h"
#include "updraft/model/Manifest.h"
#include "updraft/publish/Export.h"

#include <cstdint>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace updraft::publish {

// A vendor installer published next to (or instead of) Updraft packages: a local file that is hashed here and uploaded with
// the release, or a pinned https `url` whose `sha256` and `size` the publisher has already measured.
struct UPDRAFT_PUBLISH_EXPORT ExternalInput {
    std::string platform;
    std::string file;
    std::string url;
    std::string sha256;
    std::int64_t size = 0;
    InstallerSpec installer;
};

struct UPDRAFT_PUBLISH_EXPORT ManifestInput {
    std::string product, version;      // needed when there are no packages to read them from; must agree with them otherwise
    std::vector<ExternalInput> externals;
    std::vector<std::string> packages; // .upkg files, one per platform; product+version must agree
    std::string notesMarkdown;
    std::string minAgent;              // optional semver
    std::string upgradeFrom;           // optional version range, e.g. ">=1.0.0"
    bool downgradeAllowed = false;
    bool undoAllowed = true;
    bool requiresReboot = false;
    // Optional shortcuts: {version the delta upgrades FROM, .udelta file}. Each delta's header names its target
    // package, which must be one of `packages` (matched by SHA-256).
    std::vector<std::pair<std::string, std::string>> deltas;
    std::string released;              // ISO-8601 UTC; empty = now (set explicitly for reproducible builds)
};

struct UPDRAFT_PUBLISH_EXPORT BuiltManifest {
    std::string product, version;
    std::string json;                  // exact bytes that get signed and uploaded
    std::string signature;             // contents of manifest.json.sig
    std::vector<std::string> assetNames;   // the .upkg file names the manifest references
    std::vector<std::string> deltaNames;   // the .udelta file names (upload them with the packages)
};

// Reads each package's header, hashes it, and emits a signed manifest.json that the agent's parser accepts
// (the result is round-tripped through Manifest::fromJson before being returned).
class UPDRAFT_PUBLISH_EXPORT ManifestBuilder {
public:
    static base::Result<BuiltManifest> build(const ManifestInput &in, std::string_view secretKey);

private:
    ManifestBuilder(const ManifestInput &in) : m_in(in) {}
    std::string addPackage(const std::string &path);      // "" or why it was refused
    std::string addExternal(const ExternalInput &e);
    std::string addDelta(const std::string &fromVersion, const std::string &path);
    std::string claimName(const std::string &path, std::string *name);   // the file name, unless already used
    std::string unreadable(const std::string &path);   // an Io refusal
    base::Json document() const;

    const ManifestInput &m_in;
    BuiltManifest m_out;
    base::Json::Array m_artifacts;
    std::set<std::string> m_platforms, m_assets;
    base::Error::Kind m_kind = base::Error::Kind::Parse;   // of the last refusal
};

} // namespace updraft::publish
