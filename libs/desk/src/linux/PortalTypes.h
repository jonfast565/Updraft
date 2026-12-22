#pragma once
#include "updraft/base/Json.h"
#include "updraft/desk/Types.h"

#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace updraft::desk {

// What the running desktop's portal says it offers. Read at run time, never assumed from the desktop's name.
struct PortalFacts {
    enum : std::uint32_t { Monitor = 1, Keyboard = 1, Pointer = 2, CursorEmbedded = 2 };
    std::uint32_t castVersion = 0, sources = 0, cursors = 0;      // ScreenCast; version 0 = there is none
    std::uint32_t remoteVersion = 0, devices = 0;                 // RemoteDesktop
    Permissions permissions() const;
    bool eis() const { return remoteVersion >= 2; }               // ConnectToEIS
    bool castTokens() const { return castVersion >= 4; }
    bool remoteTokens() const { return remoteVersion >= 2; }
};

// One screen the person chose: its PipeWire node, and where it is in the desktop's own coordinates.
struct PortalStream {
    std::uint32_t node = 0;
    double x = 0, y = 0, width = 0, height = 0;                   // width 0 = not said
    int pixelsWide = 0, pixelsHigh = 0;                           // its pictures' size, which scaling makes another; 0 = none came yet
    std::string mapping;                                          // names the same screen to libei
    // A position from 0..1 of the screen to the stream's coordinates; `pixels*` are used when the portal gave no size.
    std::pair<double, double> at(double px, double py, int pixelsWide, int pixelsHigh) const;
    // For the portal's own input calls GNOME counts in the picture's pixels, others in the desktop's units, as the portal's
    // description says. Nothing in the portal tells which, so this goes by XDG_CURRENT_DESKTOP ("ubuntu:GNOME"). The portal
    // refuses what lies outside the units, so on a scaled GNOME a part is out of reach, but no click lands elsewhere.
    static bool notifyInPixels(const std::string &currentDesktop);
    PortalStream forNotify(const std::string &currentDesktop) const;
};

// What Start answered: {"streams": [[node, {...}], ...], "devices": n, "restore_token": "..."}.
struct PortalGrant {
    std::vector<PortalStream> streams;
    std::uint32_t devices = 0;
    std::string restoreToken;
    static std::optional<PortalGrant> read(const base::Json &results, std::string *why);
};

// The single-use tokens that let the portal skip its dialog when the person agreed to that there: one for seeing, one
// for controlling, in a file only this user can read.
class TokenStore {
public:
    explicit TokenStore(std::string file) : m_file(std::move(file)) {}
    std::string load(Scope scope) const;
    void save(Scope scope, const std::string &token) const;       // "" forgets it

private:
    base::Json all() const;
    std::string m_file;
};

} // namespace updraft::desk
