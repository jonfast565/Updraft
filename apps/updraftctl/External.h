#pragma once
#include "updraft/publish/ManifestBuilder.h"

#include <optional>
#include <string>
#include <vector>

// Vendor installers as release artifacts.
//   updraftctl external add FILE|--url URL --platform P [--type auto|msi|nsis|inno|pkg|qtifw|custom] ... -o SPEC.json
// writes the description that `release create --external SPEC.json` reads.
class ExternalCommand
{
public:
    static int run(const std::vector<std::string>& args); // the arguments after "external"
    // Reads the descriptions into builder inputs. A pinned url without a sha256/size is downloaded once here to measure it.
    static std::optional<std::vector<updraft::publish::ExternalInput>> load(const std::vector<std::string>& specFiles,
                                                                            std::string* why);
};
