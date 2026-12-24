#pragma once
#include "updraft/base/Time.h"
#include "updraft/keys/KeyRing.h"
#include "updraft/model/KeyChain.h"
#include "updraft/rotation/Readiness.h"
#include "updraft/rotation/RotationRecord.h"

#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace updraft::rotation {

enum class Stage {
    Off,           // not set up on this computer
    Idle,          // one key
    Introducing,   // the new key is published; the old one still signs
    Confirming,    // the new key signs; the old one is still good
    Stuck,         // `problem` says why nothing can go on
};

struct UPDRAFT_ROTATION_EXPORT Status {
    Stage stage = Stage::Off;
    std::string problem;
    std::vector<Holdup> holdups;
    std::string since;                  // of this step
    int daysLeft = 0;                   // Idle: until the next rotation
    std::string oldKey, newKey;         // raw; Introducing and Confirming
    std::vector<std::string> done;      // what this run did, a line each
};

// Replaces the key that signs policies and releases, and commands where it signs those too:
//   make the next key and back it up -> publish it in keys.json -> wait until every known machine trusts it -> sign the policy
//   with it -> wait until every machine took that policy -> retire the old key.
// Where it stands is worked out afresh each time, from the saved keys and from what is published. So it can stop anywhere
// and go on later. Nothing happens because time went by, except the start. Blocks.
class UPDRAFT_ROTATION_EXPORT KeyRotation {
public:
    static constexpr int kDays = 90;
    struct World {
        keys::KeyRing &ring;
        std::string recordFile;
        std::string token;                                   // for GitHub
        std::function<void(const std::string &)> at = {};    // before and after each thing that lasts; a test stops it there
        std::function<base::TimePoint()> now = [] { return base::Time::now(); };
    };
    explicit KeyRotation(World w) : m_w(std::move(w)) {}

    struct Fleet { std::string server; base::Json machines; };   // `machines` of GET /admin/machines, just asked for
    // Without a list, or with another server's, nothing that depends on the machines happens.
    Status look(const std::optional<Fleet> &fleet) { return run(fleet, false); }
    Status advance(const std::optional<Fleet> &fleet) { return run(fleet, true); }

    struct Setup { std::string server; publish::Destination destination; std::string recoveryKey, backup; std::vector<std::string> repos; bool silent = false; };
    std::string setUp(const Setup &s);                            // "" or why not; writes the first backup
    std::string moveTo(const publish::Destination &to);           // policies are published elsewhere from now on
    std::string turnOff();                                        // not while two keys are in use
    std::string startNow();
    std::string excuse(const std::vector<std::string> &ids);      // hold-ups that a person saw and does not want to wait for

private:
    struct Run;
    Status run(const std::optional<Fleet> &fleet, bool act);
    std::string change(const std::function<std::string(RotationRecord &)> &edit);

    World m_w;
};

} // namespace updraft::rotation
