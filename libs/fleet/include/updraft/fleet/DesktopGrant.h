#pragma once
#include "updraft/base/Json.h"
#include "updraft/fleet/Export.h"

#include <string>
#include <string_view>

namespace updraft::fleet
{

// What a signed command for one session with one machine allows, for the holder of one single-use key. The relay's address
// is signed too, so the relay cannot send an agent elsewhere.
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

// To see a machine's screen, or also to control it.
struct UPDRAFT_FLEET_EXPORT DesktopGrant : SessionGrant
{
    enum class Scope
    {
        View,
        Control
    };
    Scope scope = Scope::View;

    static bool read(const base::Json& o, DesktopGrant* out, std::string* why);
    static base::Json toJson(const DesktopGrant& g);

    static std::string scopeName(Scope s) { return s == Scope::Control ? "control" : "view"; }
};

// A shell on the machine, as the agent's own account. A grant of its own: who may see a screen may not have this too.
struct UPDRAFT_FLEET_EXPORT TerminalGrant : SessionGrant
{
    static bool read(const base::Json& o, TerminalGrant* out, std::string* why);

    static base::Json toJson(const TerminalGrant& g) { return commonJson(g); }
};

// The machine's services, processes and log: to look at them, or also to start, stop and end them. No shell, no screen: a grant of its own too.
struct UPDRAFT_FLEET_EXPORT ManageGrant : SessionGrant
{
    bool control = false;

    static bool read(const base::Json& o, ManageGrant* out, std::string* why);

    static base::Json toJson(const ManageGrant& g) { return commonJson(g).set("scope", scopeName(g.control)); }

    static std::string scopeName(bool control) { return control ? "control" : "view"; }
};

// The bearer token of one side of one session. Both are made from keys only the server has: the machine gets its
// one with the answer to a report it signed, the console on request. So the tray app of an ordinary user gets nothing but that.
class UPDRAFT_FLEET_EXPORT RelayTicket
{
public:
    static std::string agent(std::string_view key, std::string_view session) { return make(key, "agent", session); }

    static std::string viewer(std::string_view viewerKey, std::string_view session)
    {
        return make(viewerKey, "viewer", session);
    }

private:
    static std::string make(std::string_view key, std::string_view role, std::string_view session);
};

// What a machine signs at the start of a session, with the key it joined the fleet with: what the session is for, which one it is, both
// one-time keys, and which machine this is. So the relay cannot pose as the machine, and no session's answer is of use in another.
struct UPDRAFT_FLEET_EXPORT SessionProof
{
    enum class Use
    {
        Desktop,
        Terminal,
        Manage
    };
    static std::string text(std::string_view session, std::string_view viewerKey, std::string_view hostKey,
                            std::string_view machineId, Use use = Use::Desktop);
    static bool approvedBy(std::string_view machineKey, std::string_view signature, std::string_view text);
};

} // namespace updraft::fleet
