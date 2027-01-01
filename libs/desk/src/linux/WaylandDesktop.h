// +--------------------------------------------------------------------------------------------------+
// | File:        WaylandDesktop.h                                                                    |
// | Description: Linux: shares a Wayland session through the desktop's portal, with its own dialog   |
// |              for consent.                                                                        |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "LinuxSession.h"
#include "PipeWireCapture.h"
#include "Portal.h"
#include "TokenStore.h"
#include "updraft/base/Text.h"
#include "updraft/desk/HeldInput.h"
#include "updraft/desk/WheelNotches.h"
#ifdef UPDRAFT_DESK_EI
#include "EisInput.h"
#endif

#ifdef UPDRAFT_DESK_EI
#include <xkbcommon/xkbcommon.h>
#endif
#include <atomic>
#include <cmath>
#include <cstdlib>
#include <mutex>

namespace updraft::desk
{

class WaylandDesktop final : public Desktop
{
public:
    WaylandDesktop(PortalFacts facts, const std::string& stateDir)
        : m_facts(facts),
          m_tokens(stateDir + "/desk-portal.json")
    {}

    ~WaylandDesktop() override { close(); }

    std::string backend() const override { return "wayland"; }

    Permissions permissions() override { return m_facts.permissions(); }

    SessionState sessionState() override { return m_session.state(); }

    std::string refusal() const override { return m_refusal; }

    std::string controlRefusal() const override { return m_noInput; }

    // The desktop's own dialog comes up here, unless it gave a token that lets it be skipped.
    bool open(Scope scope, std::string* err) override;

    void interrupt() override;

    void close() override;

    // The screens the person chose; until one was captured its size is the desktop's own, before scaling.
    std::vector<Display> displays() override;

    bool startCapture(int display, int, FrameSink sink, std::string* err) override;

    void stopCapture() override
    {
        std::unique_ptr<PipeWireCapture> old;
        const std::lock_guard lock(m_captureLock);
        old = std::move(m_capture);
    }

    bool inject(const InputEvent& e, std::string* err) override;

    void releaseAll() override;

    void onEnded(EndedFn f) override;

private:
    void ended(const std::string& reason);
    std::shared_ptr<Portal> openPortal(std::string* err);
    // The desktop's own dialog. Sets m_refusal.
    bool ask(Scope scope, Portal& portal, PortalGrant* grant, std::string* err);

    static std::string currentDesktop()
    {
        const char* v = std::getenv("XDG_CURRENT_DESKTOP");

        return v ? v : "";
    }

    // A macro plays without a picture, but its positions may need the picture's size: a short look at each screen tells
    // it.
    static bool learnPixels(Portal& portal, PortalGrant* grant, std::string* err);

    static int buttonCode(MouseButton b)
    {
        static constexpr int codes[] = { 0x110, 0x111, 0x112, 0x116, 0x115 }; // BTN_LEFT, RIGHT, MIDDLE, BACK, FORWARD

        return codes[int(b)];
    }

    bool post(const InputEvent& e, std::string* err);

    // Layouts name many characters, like the euro and Cyrillic, by an older keysym than the Unicode one.
    static int keysymOf(char32_t c);

    // The portal looks the characters up in its own layout; one it does not have is left out there, not replaced.
    bool typeByName(const std::string& utf8);
#ifdef UPDRAFT_DESK_EI
    // Where the portal cannot do this, its own calls still work; once it did, they are closed to this session.
    bool connectEis(Scope scope, Portal& portal, std::unique_ptr<EisInput>* eis, std::string* err) const;

    bool postEis(const InputEvent& e, int code, std::string* err)
    {
        switch (e.kind)
        {
        case InputEvent::Kind::Move:
            return m_eis->move(m_grant.streams[std::size_t(e.display)], e.x, e.y, err);
        case InputEvent::Kind::Button:
            return m_eis->button(buttonCode(e.button), e.down, err);
        case InputEvent::Kind::Key:
            return m_eis->key(code, e.down, err);
        case InputEvent::Kind::Scroll:
        {
            const int down = m_wheelY.add(e.dy);
            const int right = m_wheelX.add(e.dx);

            return (down == 0 && right == 0) || m_eis->scroll(right, down, err);
        }
        case InputEvent::Kind::Text:
            return m_eis->type(e.text, err);
        }

        return false;
    }

    std::unique_ptr<EisInput> m_eis;
#endif

    std::string m_refusal = "no-permission"; // of the last open(), whose thread reads it, as the next
    std::string m_noInput;
    const PortalFacts m_facts;
    TokenStore m_tokens;
    LinuxSession m_session;
    std::mutex m_lock;
    std::mutex m_captureLock;
    std::mutex m_endedLock;
    std::shared_ptr<Portal> m_portal;
    PortalGrant m_grant;
    bool m_control = false;
    std::atomic<bool> m_interrupted{ false };
    std::atomic<bool> m_over{ false };
    HeldInput m_held;
    WheelNotches m_wheelX;
    WheelNotches m_wheelY;
    std::unique_ptr<PipeWireCapture> m_capture;
    std::atomic<int> m_wide{ 0 };
    std::atomic<int> m_high{ 0 };
    EndedFn m_ended;
};

} // namespace updraft::desk
