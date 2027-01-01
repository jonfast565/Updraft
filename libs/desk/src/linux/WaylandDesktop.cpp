// Linux on Wayland, only ever through xdg-desktop-portal: its dialog comes on top of Updraft's own consent, and what
// the running desktop does not offer is reported as unsupported.
#include "WaylandDesktop.h"

#include "LinuxBackends.h"
#include "LinuxSession.h"
#include "PipeWireCapture.h"
#include "Portal.h"
#include "updraft/base/Text.h"
#include "updraft/desk/KeyMap.h"
#ifdef UPDRAFT_DESK_EI
#include "EisInput.h"
#endif

#ifdef UPDRAFT_DESK_EI
#include <xkbcommon/xkbcommon.h>
#endif
#include <cmath>
#include <cstdlib>
#include <mutex>

namespace updraft::desk
{

bool WaylandDesktop::open(Scope scope, std::string* err)
{
    close();

    const Permissions permissions = m_facts.permissions();

    m_refusal = "no-permission";
    m_noInput.clear();

    if (!permissions.view.empty())
    {
        *err = permissions.view;

        return false;
    }

    if (scope == Scope::Control && !permissions.control.empty())
    {
        m_noInput = "control-unsupported";
        scope = Scope::View;
    }

    const auto portal = openPortal(err);

    if (!portal)
    {
        return false;
    }

    PortalGrant grant;

    if (!ask(scope, *portal, &grant, err))
    {
        close();
        return false;
    }

    // A screen without control is good enough to go on with, but is asked for anew the next time.
    if (m_noInput != "no-interaction")
    {
        m_tokens.save(scope, grant.restoreToken);
    }
    else
    {
        scope = Scope::View;
    }

    const auto onClosed = [this]
    {
        ended("portal-closed");
    };

    portal->onClosed(onClosed);

#ifdef UPDRAFT_DESK_EI
    std::unique_ptr<EisInput> eis;

    if (!connectEis(scope, *portal, &eis, err))
    {
        close();
        return false;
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

std::shared_ptr<Portal> WaylandDesktop::openPortal(std::string* err)
{
    auto bus = Bus::open({}, err);

    if (!bus)
    {
        return nullptr;
    }

    auto portal = std::make_shared<Portal>(std::move(bus));
    const std::lock_guard lock(m_lock);

    m_portal = portal;
    return portal;
}

bool WaylandDesktop::ask(Scope scope, Portal& portal, PortalGrant* grant, std::string* err)
{
    const std::string token = m_tokens.load(scope);

    m_tokens.save(scope, {}); // single use; and one that is refused must not be offered again

    Portal::Outcome outcome = portal.start(scope, m_facts, token, grant, err);

    if (outcome == Portal::Outcome::Failed && !token.empty() && !m_interrupted)
    {
        outcome = portal.start(scope, m_facts, {}, grant, err);
    }

    if (outcome == Portal::Outcome::NoControl)
    {
        m_noInput = "no-interaction";
    }

    m_refusal = outcome == Portal::Outcome::Refused ? "declined" : "capture";
    return outcome == Portal::Outcome::Ok || outcome == Portal::Outcome::NoControl;
}

#ifdef UPDRAFT_DESK_EI
bool WaylandDesktop::connectEis(Scope scope, Portal& portal, std::unique_ptr<EisInput>* eis, std::string* err) const
{
    std::string why; // not said: there is another way
    Fd fd = scope == Scope::Control && m_facts.eis() ? portal.connectToEis(&why) : Fd();

    if (!fd)
    {
        return true;
    }

    *eis = EisInput::connect(std::move(fd), err);

    return *eis != nullptr;
}
#endif

void WaylandDesktop::interrupt()
{
    m_interrupted = true;

    const std::lock_guard lock(m_lock);

    if (m_portal)
    {
        m_portal->interrupt();
    }
}

void WaylandDesktop::close()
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

std::vector<Display> WaylandDesktop::displays()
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

bool WaylandDesktop::startCapture(int display, int, FrameSink sink, std::string* err)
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

    const auto onCaptureEnded = [this]
    {
        ended("portal-closed");
    };

    auto capture = std::make_unique<PipeWireCapture>(std::move(sink), onCaptureEnded);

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

bool WaylandDesktop::inject(const InputEvent& e, std::string* err)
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

void WaylandDesktop::releaseAll()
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

void WaylandDesktop::onEnded(EndedFn f)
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

void WaylandDesktop::ended(const std::string& reason)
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

bool WaylandDesktop::learnPixels(Portal& portal, PortalGrant* grant, std::string* err)
{
    for (PortalStream& s : grant->streams)
    {
        Fd fd = portal.openPipeWire(err);

        if (!fd)
        {
            return false;
        }

        const auto sink = [](Frame) {};
        const auto lost = [] {};
        PipeWireCapture look(sink, lost);

        if (!look.start(std::move(fd), s.node, err))
        {
            return false;
        }

        s.pixelsWide = look.width();
        s.pixelsHigh = look.height();
    }

    return true;
}

bool WaylandDesktop::post(const InputEvent& e, std::string* err)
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
        const PortalStream stream = m_grant.streams[std::size_t(e.display)].forNotify(currentDesktop());
        const auto [x, y] = stream.at(e.x, e.y, m_wide, m_high);

        return said(m_portal->move(stream.node, x, y));
    }
    case InputEvent::Kind::Button:
        return said(m_portal->button(buttonCode(e.button), e.down));
    case InputEvent::Kind::Key:
        return said(m_portal->key(*code, e.down));
    case InputEvent::Kind::Scroll:
    {
        const int down = m_wheelY.add(e.dy);
        const int right = m_wheelX.add(e.dx);

        return said((down == 0 || m_portal->scroll(0, down)) && (right == 0 || m_portal->scroll(1, right)));
    }
    case InputEvent::Kind::Text:
        return said(typeByName(e.text));
    }

    return false;
}

int WaylandDesktop::keysymOf(char32_t c)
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

bool WaylandDesktop::typeByName(const std::string& utf8)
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
