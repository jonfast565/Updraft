// +--------------------------------------------------------------------------------------------------+
// | File:        SavedKey.h                                                                          |
// | Description: One of this person's keys.                                                          |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/keys/Export.h"
#include "updraft/keys/State.h"

#include <string>

namespace updraft::keys
{

// One of this person's keys. What it may approve is in the trust file, under their account. What is known without
// asking the system for its secret.
struct UPDRAFT_KEYS_EXPORT SavedKey
{
    std::string publicKey; // 32 raw bytes
    State state = State::Active;
    std::string added; // RFC 3339, UTC
};

} // namespace updraft::keys
