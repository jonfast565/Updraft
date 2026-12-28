#include "Portal.h"

#include "updraft/base/Crypto.h"
#include "updraft/desk/Display.h"

#include <algorithm>
#include <chrono>

namespace updraft::desk
{

using base::Json;

Portal::Portal(std::unique_ptr<Bus> bus)
    : m_bus(std::move(bus))
{}

Portal::~Portal()
{
    onClosed({});
    close();
    m_bus.reset(); // its thread calls onSignal: it goes before what that uses
}

std::uint32_t Portal::property(const char* interface, const char* name)
{
    const auto answer = m_bus->call(kBus, kPath, "org.freedesktop.DBus.Properties", "Get",
                                    { std::string(interface), std::string(name) }, 5000);

    return answer.ok
               ? std::uint32_t(std::clamp<std::int64_t>(answer.message.args[std::size_t(0)].asInt(0), 0, 0xFFFFFFFFLL))
               : 0;
}

PortalFacts Portal::facts()
{
    PortalFacts facts;
    facts.castVersion = property(kCast, "version");

    if (facts.castVersion)
    {
        facts.sources = property(kCast, "AvailableSourceTypes");
    }

    if (facts.castVersion >= 2)
    {
        facts.cursors = property(kCast, "AvailableCursorModes");
    }

    facts.remoteVersion = property(kRemote, "version");

    if (facts.remoteVersion)
    {
        facts.devices = property(kRemote, "AvailableDeviceTypes");
    }

    return facts;
}

Portal::Outcome Portal::request(const char* interface, const char* method, BusArgs args, BusArg::Options options,
                                Json* results, std::string* err, int timeoutMs)
{
    // The request's path is known beforehand, so its answer cannot come before anyone listens.
    std::string sender = m_bus->name().substr(1);

    std::replace(sender.begin(), sender.end(), '.', '_');

    std::string token;
    std::string path;

    {
        const std::lock_guard lock(m_lock);

        token = "updraft" + std::to_string(++m_next) + base::Crypto::toHex(base::Crypto::randomBytes(4));
        path = std::string(kPath) + "/request/" + sender + "/" + token;
    }

    options.push_back({ "handle_token", token });
    args.push_back(options);

    const auto answer = m_bus->call(kBus, kPath, interface, method, args);

    if (!answer.ok)
    {
        *err = answer.error;

        return Outcome::Failed;
    }

    if (const std::string& given = answer.message.args[std::size_t(0)].asString(); !given.empty())
    {
        path = given; // portals before 0.9 chose it
    }

    std::unique_lock lock(m_lock);

    const auto hasResponse = [&]
    {
        return m_responses.contains(path) || m_interrupted || m_gone;
    };

    const bool answered = m_wake.wait_for(lock, std::chrono::milliseconds(timeoutMs), hasResponse);

    if (m_gone && !m_interrupted)
    {
        *err = "the desktop portal stopped";

        return Outcome::Failed;
    }

    if (!answered || m_interrupted)
    {
        lock.unlock();
        m_bus->send(kBus, path, "org.freedesktop.portal.Request", "Close", {}); // takes the dialog away

        *err = answered ? "stopped"
                        : "the desktop did not answer: nobody answered its question, or it cannot share its screen";

        return Outcome::Failed;
    }

    const Response got = std::move(m_responses[path]);

    m_responses.erase(path);

    *results = got.results;

    if (got.code == 0)
    {
        return Outcome::Ok;
    }

    *err = got.code == 1 ? "refused in the desktop's own dialog" : "the desktop portal could not do it";

    return got.code == 1 ? Outcome::Refused : Outcome::Failed;
}

Portal::Outcome Portal::start(Scope scope, const PortalFacts& facts, const std::string& token, PortalGrant* grant,
                              std::string* err, int timeoutMs)
{
    const bool control = scope == Scope::Control;

    listen();

    {
        const std::lock_guard lock(m_lock);

        m_interrupted = m_gone = false;
    }

    const char* owner = control ? kRemote : kCast;
    std::string handle;
    Outcome outcome = createSession(owner, &handle, err);

    if (outcome != Outcome::Ok)
    {
        return outcome;
    }

    const BusArg::Path session
    {
        handle
    };

    const Choices choices = choicesFor(control, facts, token);
    Json results;

    if (control)
    {
        outcome = request(kRemote, "SelectDevices", { session }, choices.devices, &results, err, 10000);
    }

    if (outcome == Outcome::Ok)
    {
        outcome = request(kCast, "SelectSources", { session }, choices.sources, &results, err, 10000);
    }

    if (outcome == Outcome::Ok)
    {
        outcome = request(owner, "Start", { session, std::string() }, {}, &results, err, timeoutMs);
    }

    if (outcome != Outcome::Ok)
    {
        close();
        return outcome;
    }

    const auto readGrant = PortalGrant::read(results, err);

    if (!readGrant)
    {
        close();
        return Outcome::Failed;
    }

    constexpr std::uint32_t kBoth = PortalFacts::Keyboard | PortalFacts::Pointer;
    if (control && (readGrant->devices & kBoth) != kBoth)
    {
        close();

        *err = "control was not allowed in the desktop's own dialog";

        return Outcome::NoControl;
    }

    *grant = *readGrant;

    return Outcome::Ok;
}

void Portal::listen()
{
    if (std::exchange(m_listening, true))
    {
        return;
    }

    const auto onPortalSignal = [this](const std::string& path, const std::string& member, const Json& args)
    {
        onSignal(path, member, args);
    };

    m_bus->listen("type='signal',sender='org.freedesktop.portal.Desktop'", onPortalSignal);

    // a portal that crashed closes no session
    m_bus->call(
        "org.freedesktop.DBus", "/org/freedesktop/DBus", "org.freedesktop.DBus", "AddMatch",
        { std::string("type='signal',sender='org.freedesktop.DBus',member='NameOwnerChanged',arg0='") + kBus + "'" });
}

Portal::Outcome Portal::createSession(const char* owner, std::string* handle, std::string* err)
{
    Json results;

    const Outcome outcome = request(
        owner, "CreateSession", {},
        { { "session_handle_token", std::string("updraft") + base::Crypto::toHex(base::Crypto::randomBytes(4)) } },
        &results, err, 10000);
    if (outcome != Outcome::Ok)
    {
        return outcome;
    }

    *handle = results["session_handle"].asString();

    if (handle->empty() || handle->front() != '/')
    {
        *err = "the portal's answer is not understood";

        return Outcome::Failed;
    }

    const std::lock_guard lock(m_lock);

    m_session = *handle;
    return Outcome::Ok;
}

Portal::Choices Portal::choicesFor(bool control, const PortalFacts& facts, const std::string& token)
{
    Choices choices;

    choices.sources.push_back({ "types", std::uint32_t(PortalFacts::Monitor) });
    choices.sources.push_back({ "multiple", true });

    if (facts.cursors & PortalFacts::CursorEmbedded)
    {
        choices.sources.push_back({ "cursor_mode", std::uint32_t(PortalFacts::CursorEmbedded) });
    }

    // the token goes to whichever interface owns the session; 2 = until the person takes it back
    BusArg::Options& keeper = control ? choices.devices : choices.sources;
    const bool keepsTokens = control ? facts.remoteTokens() : facts.castTokens();

    if (keepsTokens)
    {
        keeper.push_back({ "persist_mode", std::uint32_t(2) });
    }

    if (keepsTokens && !token.empty())
    {
        keeper.push_back({ "restore_token", token });
    }

    if (control)
    {
        choices.devices.push_back({ "types", std::uint32_t(PortalFacts::Keyboard | PortalFacts::Pointer) });
    }

    return choices;
}

void Portal::interrupt()
{
    {
        const std::lock_guard lock(m_lock);

        m_interrupted = true;
    }

    m_wake.notify_all();
}

void Portal::onSignal(const std::string& path, const std::string& member, const Json& args)
{
    std::function<void()> closed;

    {
        const std::lock_guard lock(m_lock);

        if (member == "Response")
        {
            Response response;
            response.code = std::uint32_t(args[std::size_t(0)].asInt(2));
            response.results = args[std::size_t(1)];

            if (m_responses.size() < 32)
            {
                m_responses[path] = std::move(response);
            }
        }
        else if (member == "Closed" && !m_session.empty() && path == m_session)
        {
            m_session.clear();
            closed = m_closed;
        }
        else if (portalLeft(member, args))
        {
            m_gone = true;

            if (!std::exchange(m_session, {}).empty())
            {
                closed = m_closed;
            }
        }
    }

    m_wake.notify_all();

    if (closed)
    {
        closed();
    }
}

// "Disconnected" is libdbus's own word for a bus that went away.
bool Portal::portalLeft(const std::string& member, const Json& args)
{
    if (member == "Disconnected")
    {
        return true;
    }

    return member == "NameOwnerChanged" && args[std::size_t(0)].asString() == kBus &&
           !args[std::size_t(1)].asString().empty();
}

Fd Portal::openPipeWire(std::string* err)
{
    auto answer =
        m_bus->call(kBus, kPath, kCast, "OpenPipeWireRemote",
        {
            BusArg::Path
            {
            session()
            },
            BusArg::Options{}
        });

    if (answer.ok && !answer.message.fds.empty())
    {
        return std::move(answer.message.fds.front());
    }

    *err = answer.ok ? "the portal gave no video connection" : answer.error;

    return {};
}

Fd Portal::connectToEis(std::string* err)
{
    auto answer = m_bus->call(kBus, kPath, kRemote, "ConnectToEIS",
    {
        BusArg::Path
        {
        session()
        },
        BusArg::Options{}
    });

    if (answer.ok && !answer.message.fds.empty())
    {
        return std::move(answer.message.fds.front());
    }

    *err = answer.ok ? "the portal gave no input connection" : answer.error;

    return {};
}

std::string Portal::session()
{
    const std::lock_guard lock(m_lock);

    return m_session.empty() ? std::string("/") : m_session;
}

void Portal::close()
{
    std::string handle;

    {
        const std::lock_guard lock(m_lock);

        handle = std::exchange(m_session, {});
    }

    if (!handle.empty() && m_bus)
    {
        m_bus->call(kBus, handle, "org.freedesktop.portal.Session", "Close", {}, 2000);
    }
}

void Portal::onClosed(std::function<void()> f)
{
    const std::lock_guard lock(m_lock);

    m_closed = std::move(f);
}

// Waits for the answer (under a millisecond): the portal takes calls on several threads, so a release sent right behind
// its press can overtake it, and the key or button stays down.
bool Portal::notify(const char* method, BusArgs rest)
{
    const std::string handle = session();

    if (handle == "/")
    {
        return false;
    }

    BusArgs args
    {
        BusArg::Path
        {
            handle
        },
        BusArg::Options{}
    };

    args.insert(args.end(), rest.begin(), rest.end());
    return m_bus->call(kBus, kPath, kRemote, method, args, 2000).ok;
}

bool Portal::move(std::uint32_t node, double x, double y)
{
    return notify("NotifyPointerMotionAbsolute", { node, x, y });
}

bool Portal::button(int code, bool down)
{
    return notify("NotifyPointerButton", { std::int32_t(code), std::uint32_t(down) });
}

bool Portal::key(int code, bool down)
{
    return notify("NotifyKeyboardKeycode", { std::int32_t(code), std::uint32_t(down) });
}

bool Portal::keysym(int sym, bool down)
{
    return notify("NotifyKeyboardKeysym", { std::int32_t(sym), std::uint32_t(down) });
}

bool Portal::scroll(std::uint32_t axis, int steps)
{
    return notify("NotifyPointerAxisDiscrete", { axis, std::int32_t(steps) });
}

} // namespace updraft::desk
