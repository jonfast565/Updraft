// +--------------------------------------------------------------------------------------------------+
// | File:        Portal.h                                                                            |
// | Description: One conversation with xdg-desktop-portal: a ScreenCast session to see a screen, or  |
// |              a RemoteDesktop session with the screens chosen on it to control one too, so the    |
// |              person gets a single dialog from their desktop.                                     |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "Bus.h"
#include "BusArg.h"
#include "Fd.h"
#include "PortalFacts.h"
#include "PortalGrant.h"
#include "updraft/desk/Display.h"

#include <condition_variable>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <string>

namespace updraft::desk
{

// One conversation with xdg-desktop-portal: a ScreenCast session to see a screen, or a RemoteDesktop session with the
// screens chosen on it to control one too, so the person gets a single dialog from their desktop. Nothing here can
// skip that dialog; a restore token is only what the portal itself gave out for that purpose.
class Portal
{
public:
    enum class Outcome
    {
        Ok,
        Refused,
        NoControl,
        Failed
    }; // Refused: the person said no in the portal's dialog; NoControl: only yes to being seen

    explicit Portal(std::unique_ptr<Bus> bus);
    ~Portal();

    PortalFacts facts(); // no dialog
    // Blocks while the portal's dialog is up, for at most `timeoutMs`; interrupt() ends the wait and takes the dialog
    // down.
    Outcome start(Scope scope, const PortalFacts& facts, const std::string& token, PortalGrant* grant, std::string* err,
                  int timeoutMs = 180000);
    void interrupt();
    Fd openPipeWire(std::string* err);      // the frames of the session that started
    Fd connectToEis(std::string* err);      // input through libei; after it the calls below no longer work
    void close();                           // ends the session, as the person's desktop also can:
    void onClosed(std::function<void()> f); // on the bus's thread; also when the portal or the bus itself goes

    // Input through the portal itself. Codes are evdev's; false when it could not be sent.
    bool move(std::uint32_t node, double x, double y);
    bool button(int code, bool down);
    bool key(int code, bool down);
    bool keysym(int sym, bool down);
    bool scroll(std::uint32_t axis, int steps); // 0 = vertical, 1 = horizontal

private:
    struct Response
    {
        std::uint32_t code = 2;
        base::Json results;
    };

    // What the person is asked for.
    struct Choices
    {
        BusArg::Options sources;
        BusArg::Options devices;
    };

    static constexpr const char* kBus = "org.freedesktop.portal.Desktop";
    static constexpr const char* kPath = "/org/freedesktop/portal/desktop";
    static constexpr const char* kCast = "org.freedesktop.portal.ScreenCast";
    static constexpr const char* kRemote = "org.freedesktop.portal.RemoteDesktop";

    std::uint32_t property(const char* interface, const char* name);
    // Calls a method that answers through a Request object; `args` come before its options.
    Outcome request(const char* interface, const char* method, BusArgs args, BusArg::Options options,
                    base::Json* results, std::string* err, int timeoutMs);
    void listen(); // once
    Outcome createSession(const char* owner, std::string* handle, std::string* err);
    static Choices choicesFor(bool control, const PortalFacts& facts, const std::string& token);
    void onSignal(const std::string& path, const std::string& member, const base::Json& args);
    static bool portalLeft(const std::string& member, const base::Json& args);
    bool notify(const char* method, BusArgs rest);
    std::string session();

    std::unique_ptr<Bus> m_bus;
    std::mutex m_lock;
    std::condition_variable m_wake;
    std::map<std::string, Response> m_responses; // by request path
    std::string m_session;
    std::function<void()> m_closed;
    int m_next = 0;
    bool m_interrupted = false;
    bool m_listening = false;
    bool m_gone = false;
};

} // namespace updraft::desk
