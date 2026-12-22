#pragma once
#include "updraft/base/Json.h"
#include "updraft/fleet/Export.h"

#include <string>
#include <string_view>

namespace updraft::fleet {

// What a signed desktop command allows: one session on one machine, to see its screen or also to control it, for the
// holder of one single-use key. The relay's address is signed too, so the relay cannot send an agent elsewhere.
struct UPDRAFT_FLEET_EXPORT DesktopGrant {
    enum class Scope { View, Control };
    static constexpr int kMaxMinutes = 8 * 60;

    std::string session;        // 32 lower-case hex digits, made for this grant
    Scope scope = Scope::View;
    int minutes = 30;           // the longest the session may last, from when it starts
    std::string viewerKey;      // the console's one-time X25519 public key, 32 bytes
    std::string relay;          // wss://host[:port][/path], or ws:// to this machine

    static bool read(const base::Json &o, DesktopGrant *out, std::string *why);
    static base::Json toJson(const DesktopGrant &g);
    static std::string newSession();
    static bool validSession(std::string_view s);
    static bool validRelay(std::string_view url);
    static std::string scopeName(Scope s) { return s == Scope::Control ? "control" : "view"; }
};

// The bearer token of one side of one session. The machine's is made from the report token, the console's from a key only
// the server has, which gives it out on request. So no fleet-wide token is sent on the relay's socket, nor given to the
// tray app of an ordinary user.
class UPDRAFT_FLEET_EXPORT RelayTicket {
public:
    static std::string agent(std::string_view reportToken, std::string_view session) { return make(reportToken, "agent", session); }
    static std::string viewer(std::string_view viewerKey, std::string_view session) { return make(viewerKey, "viewer", session); }

private:
    static std::string make(std::string_view key, std::string_view role, std::string_view session);
};

// The machine's own Ed25519 key. The agent signs each session's handshake with it, so the relay cannot pose as the
// machine; the console remembers the public half.
class UPDRAFT_FLEET_EXPORT MachineKey {
public:
    // Reads the key file, or makes one (0600) when there is none. False and *err when it cannot be read or written:
    // a damaged file is not replaced, since that would look like another machine to every console.
    bool load(const std::string &file, std::string *err);
    const std::string &publicKey() const { return m_public; }   // 32 bytes
    std::string sign(std::string_view transcript) const;

    // For people to compare: the console shows it, and `updraftd desk-fingerprint` prints it on the machine itself.
    static std::string fingerprint(std::string_view publicKey);
    // What is signed: the session, both one-time keys, and which machine it is.
    static std::string transcript(std::string_view session, std::string_view viewerKey, std::string_view hostKey, std::string_view machineId);

private:
    std::string m_public, m_secret;
};

} // namespace updraft::fleet
