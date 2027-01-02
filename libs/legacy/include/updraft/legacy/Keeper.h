// +--------------------------------------------------------------------------------------------------+
// | File:        Keeper.h                                                                            |
// | Description: When the keeper, a small program beside the client, opens the client again because  |
// |              it is gone.                                                                         |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/legacy/Export.h"

#include <cstdint>

namespace updraft::legacy
{

// When the keeper, a small program beside the client, opens the client again because it is gone. Somebody who quit it
// is left alone until the computer starts again.
class UPDRAFT_LEGACY_EXPORT Keeper
{
public:
    // What the client left behind about itself (KeeperMark).
    enum class Mark
    {
        None,     // a person quit it, or it never ran
        Runs,     // it runs, or ended without a word
        Replacing // a newer version is taking its place
    };

    static constexpr std::int64_t kOften = 10;          // seconds between two looks
    static constexpr std::int64_t kStarting = 60;       // the system opens the client itself when it starts
    static constexpr std::int64_t kReplacing = 15 * 60; // then the newer version is not coming
    static constexpr std::int64_t kSettled = 10 * 60;   // it ran this long: what was wrong before is over

    // One look, `now` in seconds of a clock that goes on: whether the client is to be opened now.
    bool opens(bool runs, Mark mark, std::int64_t now);

private:
    void saw(std::int64_t now);
    std::int64_t patience(Mark mark) const; // how long it may be gone

    static constexpr std::int64_t kNone = -1;
    bool m_seen = false;         // since the keeper started
    std::int64_t m_ran = kNone;  // since when it runs
    std::int64_t m_gone = kNone; // since when it doesn't, or when it was last opened
    std::int64_t m_last = 0;
    int m_tries = 0;
};

} // namespace updraft::legacy
