// +--------------------------------------------------------------------------------------------------+
// | File:        ReleaseDocuments.h                                                                  |
// | Description: The manifest of a release and its signature, by their names.                        |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/github/Export.h"
#include "updraft/github/Release.h"
#include "updraft/github/ReleaseAsset.h"

#include <string>
#include <vector>

namespace updraft
{

// The manifest of a release and its signature, by their names. A release that holds several products has one for each,
// called after the product; otherwise it is just manifest.json.
struct UPDRAFT_GITHUB_EXPORT ReleaseDocuments
{
    static constexpr const char* kManifest = "manifest.json";
    static constexpr const char* kSignature = ".sig"; // after the manifest's name

    const ReleaseAsset* manifest = nullptr; // both of the release's, or both null
    const ReleaseAsset* signature = nullptr;

    bool there() const { return manifest && signature; }

    static std::string manifestOf(const std::string& product); // the name in a release with several products
    static ReleaseDocuments of(const Release& release, const std::string& product);
    static std::vector<ReleaseDocuments> all(const Release& release); // whatever product they are for

private:
    static ReleaseDocuments named(const Release& release, const std::string& manifest);
};

} // namespace updraft
