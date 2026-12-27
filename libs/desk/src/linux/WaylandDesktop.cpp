// Linux on Wayland, only ever through xdg-desktop-portal: its dialog comes on top of Updraft's own consent, and what
// the running desktop does not offer is reported as unsupported.
#include "LinuxBackends.h"
#include "LinuxSession.h"
#include "PipeWireCapture.h"
#include "Portal.h"

#ifdef UPDRAFT_DESK_EI
#include "EisInput.h"

#include <xkbcommon/xkbcommon.h>
#endif

#include "updraft/base/Text.h"
#include "updraft/desk/KeyMap.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdlib>
#include <mutex>

namespace updraft::desk
{

namespace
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

    // The desktop's own dialog comes up here, unless it gave a token that lets it be skipped.
    bool open(Scope scope, std::string* err) override
    {
        close();
        const Permissions p = m_facts.permissions();
        const std::string& no = scope == Scope::Control ? p.control : p.view;
        m_refusal = "no-permission";

        if (!no.empty())
        {
            *err = no;
            return false;
        }

        auto bus = Bus::open({}, err);

        if (!bus)
        {
            return false;
        }

        auto portal = std::make_shared<Portal>(std::move(bus));

        {
            const std::lock_guard lock(m_lock);
            m_portal = portal;
        }

        PortalGrant grant;
        const std::string token = m_tokens.load(scope);
        m_tokens.save(scope, {}); // single use; and one that is refused must not be offered again
        Portal::Outcome o = portal->start(scope, m_facts, token, &grant, err);

        if (o == Portal::Outcome::Failed && !token.empty() && !m_interrupted)
        {
            o = portal->start(scope, m_facts, {}, &grant, err);
        }

        m_refusal = o == Portal::Outcome::Refused     ? "declined"
                    : o == Portal::Outcome::NoControl ? "no-interaction"
                                                      : "capture";

        if (o != Portal::Outcome::Ok)
        {
            close();
            return false;
        }

        m_tokens.save(scope, grant.restoreToken);
        portal->onClosed(
            [this]
            {
                ended("portal-closed");
            });
#ifdef UPDRAFT_DESK_EI
        // Where the portal cannot do this, its own calls still work; once it did, they are closed to this session.
        std::unique_ptr<EisInput> eis;

        std::string why;
        if (Fd fd = scope == Scope::Control && m_facts.eis() ? portal->connectToEis(&why) : Fd())
        {
            eis = EisInput::connect(std::move(fd), err);

            if (!eis)
            {
                close();
                return false;
            }
        }

        const bool notify = scope == Scope::Control && !eis;
#else
        const bool notify = scope == Scope::Control;
#endif

        if (notify && PortalStream::notifyInPixels(currentDesktop()) && !learnPixels(*portal, &grant, err))
        {
            close();
            return false;
        }

        const std::lock_guard lock(m_lock);
        m_grant = grant;
        m_control = scope == Scope::Control;
#ifdef UPDRAFT_DESK_EI
        m_eis = std::move(eis);
#endif
        return true;
    }

    void interrupt() override
    {
        m_interrupted = true;
        const std::lock_guard lock(m_lock);

        if (m_portal)
        {
            m_portal->interrupt();
        }
    }

    void close() override
    {
        stopCapture();
        releaseAll();
        std::shared_ptr<Portal> portal;

        {
            const std::lock_guard lock(m_lock);
#ifdef UPDRAFT_DESK_EI
            m_eis.reset();
#endif
            portal = std::move(m_portal);
            m_grant = {};
            m_control = false;
        }

        if (portal)
        {
            portal->onClosed({});
        }

        portal.reset();
        m_interrupted = m_over = false;
    }

    // The screens the person chose; until one was captured its size is the desktop's own, before scaling.
    std::vector<Display> displays() override
    {
        const std::lock_guard lock(m_lock);
        std::vector<Display> out;

        for (const PortalStream& s : m_grant.streams)
        {
            out.push_back(
            {
                "Shared screen " + std::to_string(out.size() + 1), s.pixelsWide > 0 ? s.pixelsWide : int(s.width),
                s.pixelsHigh > 0 ? s.pixelsHigh : int(s.height), out.empty()
            });
        }

        return out;
    }

    bool startCapture(int display, int, FrameSink sink, std::string* err) override
    {
        stopCapture();
        std::shared_ptr<Portal> portal;
        std::uint32_t node = 0;

        {
            const std::lock_guard lock(m_lock);

            if (!m_portal || display < 0 || std::size_t(display) >= m_grant.streams.size())
            {
                *err = "no such display";
                return false;
            }

            portal = m_portal;
            node = m_grant.streams[std::size_t(display)].node;
        }

        Fd fd = portal->openPipeWire(err);

        if (!fd)
        {
            return false;
        }

        auto capture = std::make_unique<PipeWireCapture>(std::move(sink),
                                                         [this]
                                                         {
                                                             ended("portal-closed");
                                                         });

        if (!capture->start(std::move(fd), node, err))
        {
            return false;
        }

        m_wide = capture->width();
        m_high = capture->height();

        {
            const std::lock_guard lock(m_lock);

            if (std::size_t(display) < m_grant.streams.size())
            {
                m_grant.streams[std::size_t(display)].pixelsWide = m_wide;
                m_grant.streams[std::size_t(display)].pixelsHigh = m_high;
            }
        }

        const std::lock_guard lock(m_captureLock);
        m_capture = std::move(capture);
        return true;
    }

    void stopCapture() override
    {
        std::unique_ptr<PipeWireCapture> old;
        const std::lock_guard lock(m_captureLock);
        old = std::move(m_capture);
    }

    bool inject(const InputEvent& e, std::string* err) override
    {
        const std::lock_guard lock(m_lock);

        if (!m_portal || !m_control)
        {
            *err = "control was not allowed";
            return false;
        }

        if (m_over)
        {
            *err = "the desktop ended the sharing";
            return false;
        }

        const bool taken = post(e, err);

        if (taken || e.down)
        {
            m_held.note(e); // a press may have arrived though its answer did not
        }

        return taken;
    }

    void releaseAll() override
    {
        const std::lock_guard lock(m_lock);

        std::string ignored;
        for (const InputEvent& e : m_held.takeReleases())
        {
            if (m_portal)
            {
                post(e, &ignored);
            }
        }
    }

    void onEnded(EndedFn f) override
    {
        {
            const std::lock_guard lock(m_endedLock);
            m_ended = f;
        }

        if (f && m_over)
        {
            f("portal-closed"); // it ended before anyone asked to be told
        }
    }

private:
    void ended(const std::string& reason)
    {
        if (m_over.exchange(true))
        {
            return; // the portal and the video may both tell
        }

        EndedFn f;

        {
            const std::lock_guard lock(m_endedLock);
            f = m_ended;
        }

        if (f)
        {
            f(reason);
        }
    }

    static std::string currentDesktop()
    {
        const char* v = std::getenv("XDG_CURRENT_DESKTOP");
        return v ? v : "";
    }

    // A macro plays without a picture, but its positions may need the picture's size: a short look at each screen tells it.
    static bool learnPixels(Portal& portal, PortalGrant* grant, std::string* err)
    {
        for (PortalStream& s : grant->streams)
        {
            Fd fd = portal.openPipeWire(err);

            if (!fd)
            {
                return false;
            }

            PipeWireCapture look([](Frame) {}, [] {});

            if (!look.start(std::move(fd), s.node, err))
            {
                return false;
            }

            s.pixelsWide = look.width();
            s.pixelsHigh = look.height();
        }

        return true;
    }

    static int buttonCode(MouseButton b)
    {
        static constexpr int codes[] = { 0x110, 0x111, 0x112, 0x116, 0x115 }; // BTN_LEFT, RIGHT, MIDDLE, BACK, FORWARD
        return codes[int(b)];
    }

    bool post(const InputEvent& e, std::string* err)
    {
        const auto code = e.kind == InputEvent::Kind::Key ? KeyMap::evdev(e.usage) : std::optional<std::uint16_t>(0);

        if (!code)
        {
            *err = "this key does not exist here";
            return false;
        }

        if (e.kind == InputEvent::Kind::Move && (e.display < 0 || std::size_t(e.display) >= m_grant.streams.size()))
        {
            *err = "no such display";
            return false;
        }

#ifdef UPDRAFT_DESK_EI
        if (m_eis)
        {
            return postEis(e, *code, err);
        }
#endif

        const auto said = [err](bool ok)
        {
            if (!ok)
            {
                *err = "the desktop did not take the input";
            }

            return ok;
        };

        switch (e.kind)
        {
        case InputEvent::Kind::Move:
        {
            const PortalStream s = m_grant.streams[std::size_t(e.display)].forNotify(currentDesktop());
            const auto [x, y] = s.at(e.x, e.y, m_wide, m_high);
            return said(m_portal->move(s.node, x, y));
        }
        case InputEvent::Kind::Button:
            return said(m_portal->button(buttonCode(e.button), e.down));
        case InputEvent::Kind::Key:
            return said(m_portal->key(*code, e.down));
        case InputEvent::Kind::Scroll:
        {
            const int down = m_wheelY.add(e.dy), right = m_wheelX.add(e.dx);
            return said((down == 0 || m_portal->scroll(0, down)) && (right == 0 || m_portal->scroll(1, right)));
        }
        case InputEvent::Kind::Text:
            return said(typeByName(e.text));
        }

        return false;
    }

    // Layouts name many characters, like the euro and Cyrillic, by an older keysym than the Unicode one.
    static int keysymOf(char32_t c)
    {
        if (c == '\n')
        {
            return 0xFF0D; // Return
        }

        if (c == '\t')
        {
            return 0xFF09;
        }

#ifdef UPDRAFT_DESK_EI
        return int(xkb_utf32_to_keysym(c));
#else
        return int(c < 0x100 || c == 0x20AC ? c : 0x01000000 | c);
#endif
    }

    // The portal looks the characters up in its own layout; one it does not have is left out there, not replaced.
    bool typeByName(const std::string& utf8)
    {
        const std::u16string units = base::Text::toUtf16(utf8);
        bool ok = true;

        for (std::size_t i = 0; i < units.size(); ++i)
        {
            char32_t c = units[i];

            if (c >= 0xD800 && c < 0xDC00 && i + 1 < units.size())
            {
                c = 0x10000 + ((c - 0xD800) << 10) + (units[++i] - 0xDC00);
            }

            const int sym = keysymOf(c);
            ok = ok && m_portal->keysym(sym, true) && m_portal->keysym(sym, false);
        }

        return ok;
    }
#ifdef UPDRAFT_DESK_EI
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
            const int down = m_wheelY.add(e.dy), right = m_wheelX.add(e.dx);
            return (down == 0 && right == 0) || m_eis->scroll(right, down, err);
        }
        case InputEvent::Kind::Text:
            return m_eis->type(e.text, err);
        }

        return false;
    }

    std::unique_ptr<EisInput> m_eis;
#endif

    std::string m_refusal = "no-permission"; // of the last open(), whose thread reads it
    const PortalFacts m_facts;
    TokenStore m_tokens;
    LinuxSession m_session;
    std::mutex m_lock, m_captureLock, m_endedLock;
    std::shared_ptr<Portal> m_portal;
    PortalGrant m_grant;
    bool m_control = false;
    std::atomic<bool> m_interrupted{ false }, m_over{ false };
    HeldInput m_held;
    WheelNotches m_wheelX, m_wheelY;
    std::unique_ptr<PipeWireCapture> m_capture;
    std::atomic<int> m_wide{ 0 }, m_high{ 0 };
    EndedFn m_ended;
};

} // namespace

std::unique_ptr<Desktop> LinuxBackends::wayland(const std::string& stateDir, std::string* why)
{
    std::string err;
    auto bus = Bus::open({}, &err);

    if (!bus)
    {
        *why = "unsupported: no D-Bus session bus (" + err + ")";
        return nullptr;
    }

    const PortalFacts facts = Portal(std::move(bus)).facts();

    if (const std::string no = facts.permissions().view; !no.empty())
    {
        *why = no;
        return nullptr;
    }

    return std::make_unique<WaylandDesktop>(facts, stateDir);
}

} // namespace updraft::desk
