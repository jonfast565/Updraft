#pragma once
#include "updraft/core/Export.h"
#include <QString>

namespace updraft {

// Deterministic staged-rollout bucket in [0, 99] for a machine/product/version.
// Uses SHA-256 (not qHash, which is seeded per process) so a machine stays in
// the same bucket across restarts and across OSes.
UPDRAFT_CORE_EXPORT int rolloutBucket(const QString &machineId, const QString &product, const QString &version);

} // namespace updraft
