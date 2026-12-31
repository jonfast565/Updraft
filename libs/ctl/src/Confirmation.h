// +--------------------------------------------------------------------------------------------------+
// | File:        Confirmation.h                                                                      |
// | Description: Work that cannot be undone (going back to a snapshot, deleting one) is signed only  |
// |              after a clear yes: --confirm with the snapshot's name, or the name typed at the     |
// |              question.                                                                           |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/fleet/Vms.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>

// Work that cannot be undone (going back to a snapshot, deleting one) is signed only after a clear yes: --confirm with
// the snapshot's name, or the name typed at the question. An answer that does not come (no terminal) is a no.
class Confirmation
{
public:
    // Such a command is also short-lived: sent to a host that is away, it must not lose a day's later work.
    static bool needed(const updraft::fleet::Vms& vms)
    {
        const auto matches = [](const auto& e)
        {
            return updraft::fleet::Vms::needsConfirmation(e.op);
        };

        return std::ranges::any_of(vms.vms, matches);
    }

    static bool given(const updraft::fleet::Vms& vms, const std::vector<std::string>& confirmed);
};
