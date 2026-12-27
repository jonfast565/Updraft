// +--------------------------------------------------------------------------------------------------+
// | File:        SessionGrant.h                                                                      |
// | Description: What a signed command for one session with one machine allows, for the holder of    |
// |              one single-use key.                                                                 |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"
#include "updraft/fleet/Export.h"

#include <string>
#include <string_view>

namespace updraft::fleet
{

// What a signed command for one session with one machine allows, for the holder of one single-use key. The relay's
// address is signed too, so the relay cannot send an agent elsewhere.
struct UPDRAFT_FLEET_EXPORT SessionGrant
{
    static constexpr int kUsualMinutes = 8 * 60;           // longer only with the right `unlimited-time`
    static constexpr int kMaxMinutes = 10 * 366 * 24 * 60; // what a clock can still count; nobody waits for it

    std::string session;   // 32 lower-case hex digits, made for this grant
    int minutes = 30;      // the longest the session may last, from when it starts
    std::string viewerKey; // the console's one-time X25519 public key, 32 bytes
    std::string relay;     // wss://host[:port][/path], or ws:// to this machine

    static std::string newSession();
    static bool validSession(std::string_view s);
    static bool validRelay(std::string_view url);

protected:
    // The four members above from the object called `name`, which may have one more field, `extra`.
    static bool readCommon(const base::Json& o, const std::string& name, std::string_view extra, SessionGrant* out,
                           std::string* why);
    static bool readScope(const base::Json& o, const std::string& name, bool* control, std::string* why);
    static base::Json commonJson(const SessionGrant& g);
};

} // namespace updraft::fleet
