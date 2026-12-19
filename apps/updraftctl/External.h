#pragma once
#include "updraft/publish/ManifestBuilder.h"

#include <QStringList>
#include <optional>

// Vendor installers as release artifacts.
//   updraftctl external add FILE|--url URL --platform P [--type auto|msi|nsis|inno|pkg|qtifw|custom] ... -o SPEC.json
// writes the description that `release create --external SPEC.json` reads.
int cmdExternal(const QStringList &args);

// Reads the descriptions into builder inputs. A pinned url without a sha256/size is downloaded once here to measure it.
std::optional<std::vector<updraft::publish::ExternalInput>> loadExternals(const QStringList &specFiles, QString *why);
