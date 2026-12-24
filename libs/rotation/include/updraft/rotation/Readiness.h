#pragma once
#include "updraft/base/Json.h"
#include "updraft/rotation/Export.h"

#include <chrono>
#include <cstdint>
#include <string>
#include <vector>

namespace updraft::rotation {

// Something a step waits for. A person may decide not to (RotationRecord::excused).
struct UPDRAFT_ROTATION_EXPORT Holdup {
    std::string id, name, why;
    bool machine = false;   // then `id` is the machine's
};

// Which machines are not ready, from the `machines` of the fleet server's GET /admin/machines. A machine that says nothing is not ready.
class UPDRAFT_ROTATION_EXPORT Readiness {
public:
    // Reports about keys come once a day. When a machine reports other things for longer than this, what it said about keys no longer counts.
    static constexpr std::chrono::hours kStale{48};

    static std::vector<Holdup> trusting(const base::Json &machines, const std::string &newKey, const std::string &oldKey);   // raw keys
    static std::vector<Holdup> accepted(const base::Json &machines, const std::string &newKey, const std::string &oldKey, std::int64_t serial);

private:
    static std::string whyNot(const base::Json &machine, const std::string &newFingerprint, const std::string &oldFingerprint, std::int64_t serial);
    static std::vector<Holdup> check(const base::Json &machines, const std::string &newKey, const std::string &oldKey, std::int64_t serial);
};

} // namespace updraft::rotation
