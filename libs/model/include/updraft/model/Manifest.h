// +--------------------------------------------------------------------------------------------------+
// | File:        Manifest.h                                                                          |
// | Description: manifest.json, attached to every GitHub release (with manifest.json.sig).           |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Time.h"
#include "updraft/base/Version.h"
#include "updraft/base/VersionRange.h"
#include "updraft/model/Artifact.h"
#include "updraft/model/Export.h"

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace updraft
{

// manifest.json, attached to every GitHub release (with manifest.json.sig).
struct UPDRAFT_MODEL_EXPORT Manifest
{
    std::string product;
    base::Version version;
    std::optional<base::TimePoint> released;
    std::optional<base::Version> minAgent;
    std::string notesMarkdown;
    std::vector<Artifact> artifacts;
    base::VersionRange upgradeFrom; // empty = any
    bool downgradeAllowed =
        false;               // may this version be installed manually over a newer one (policy downgrades always may)
    bool undoAllowed = true; // may a machine that just updated to this version go back to the one it had before
                             // without that version's downgrade_allowed (false: e.g. it migrates data one way)

    // Parses and validates. On failure returns nullopt and sets *error.
    static std::optional<Manifest> fromJson(std::string_view json, std::string* error = nullptr);

    const Artifact* artifactFor(std::string_view platformId) const;

    static std::optional<Artifact> parseArtifact(const base::Json& a, std::string* error);

private:
    bool readArtifacts(const base::Json& list, std::string* error);
};

} // namespace updraft
