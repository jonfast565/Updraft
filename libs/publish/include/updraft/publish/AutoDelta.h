// +--------------------------------------------------------------------------------------------------+
// | File:        AutoDelta.h                                                                         |
// | Description: Builds the upgrade shortcuts of a release: one delta per older version and          |
// |              platform, as `updraftctl delta` makes them, for ManifestInput::deltas.              |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/model/Manifest.h"
#include "updraft/publish/Export.h"

#include <cstdint>
#include <string>
#include <vector>

namespace updraft::publish
{

// Builds the upgrade shortcuts of a release: one delta per older version and platform, as `updraftctl delta` makes
// them, for ManifestInput::deltas. An agent uses only the one from the version it has, so older versions are not
// chained.
class UPDRAFT_PUBLISH_EXPORT AutoDelta
{
public:
    static constexpr std::int64_t kMaxPackageBytes = std::int64_t(1) << 30; // the reference window of a delta
    static constexpr double kMinSaving = 0.2; // less than this is not worth a second file: agents take the full package

    struct Made
    {
        // the older version, and the .udelta file
        std::string from;
        std::string platform;
        std::string path;
        std::int64_t size = 0;
        std::int64_t fullSize = 0;
    };

    struct Outcome
    {
        std::vector<Made> made;
        std::vector<std::string> skipped; // a line each: what got no delta, and why
        std::string error;                // "" unless the packages don't fit together: then nothing is made
    };

    // `older`: packages of earlier versions of the same product. The files go into `dir`.
    static Outcome make(const std::vector<std::string>& older, const std::vector<std::string>& packages,
                        const std::string& dir, int level = 19);

    // The packages of the last `versions` releases before the one in `packages`, from a folder made with --to dir:PATH.
    static std::vector<std::string> lastReleases(const std::string& root, const std::vector<std::string>& packages,
                                                 int versions, std::string* error);

private:
    struct Input;
    static bool read(const std::vector<std::string>& paths, std::vector<Input>* out, std::string* error);
    // The packages of the release in `dir` that are for the same platforms as `to`.
    static std::vector<std::string> packagesFor(const std::vector<Input>& to, const Manifest& manifest,
                                                const std::string& dir);
    static bool one(const Input& from, const Input& to, const std::string& dir, int level,
                    Outcome* out); // false: out->error
};

} // namespace updraft::publish
