// Haiku: BScreen for the picture, and a device of our own in the input_server for input. Haiku asks nobody, so Updraft's own consent is
// the only gate, as on X11.
#include "InputPost.h"

#include "updraft/base/Fs.h"
#include "updraft/base/Process.h"
#include "updraft/desk/Desktop.h"
#include "updraft/desk/KeyMap.h"
#include "updraft/desk/Pixels.h"

#include <Application.h>
#include <Bitmap.h>
#include <File.h>
#include <InterfaceDefs.h>
#include <Message.h>
#include <Roster.h>
#include <Screen.h>
#include <View.h>

#include <algorithm>
#include <atomic>
#include <cstring>
#include <filesystem>
#include <mutex>
#include <thread>

namespace updraft::desk
{

namespace
{

// The device in the input_server. Its file comes with this program; Haiku loads it as soon as it lies in the person's own add-ons.
class RemoteDevice
{
public:
    static bool ready(std::string* why)
    {
        const std::string from =
            base::Fs::utf8(base::Fs::path(base::Process::executablePath()).parent_path() / "updraft-input");
        const auto device = base::Fs::readFile(from, 4 * 1024 * 1024);

        if (!device)
        {
            *why = "the file updraft-input is missing beside Updraft";
            return false;
        }

        const char* home = std::getenv("HOME");
        const std::string server =
            std::string(home ? home : "/boot/home") + "/config/non-packaged/add-ons/input_server";
        const std::string made = server + "/updraft-input", to = server + "/devices/updraft-input";
        const port_id before = port();

        if (before >= 0 && base::Fs::readFile(to, 4 * 1024 * 1024) == device)
        {
            return true;
        }

        base::Fs::remove(to); // of another version: Haiku lets go of it

        for (int i = 0; i < 50 && port() >= 0; ++i)
        {
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
        }

        // Haiku notices a whole file that comes in from another folder, but not one that only gets its name there.
        if (!base::Fs::makeDirs(server + "/devices", why) ||
            !base::Fs::writeFileAtomic(made, *device, base::Fs::Access::KeepOrShared, why))
        {
            return false;
        }

        std::error_code ec;
        std::filesystem::rename(base::Fs::path(made), base::Fs::path(to), ec);

        if (ec)
        {
            *why = "cannot put Updraft's input device into its folder: " + ec.message();
            return false;
        }

        for (int i = 0; i < 50; ++i)
        {
            if (const port_id now = port(); now >= 0 && now != before)
            {
                return true;
            }

            std::this_thread::sleep_for(std::chrono::milliseconds(100));
        }

        *why = "Haiku did not load Updraft's input device; restart the computer";
        return false;
    }

    static bool send(InputPost p)
    {
        const port_id to = port();
        p.owner = ::getpid();
        return to >= 0 && write_port_etc(to, InputPost::kCode, &p, sizeof p, B_RELATIVE_TIMEOUT, 200000) == B_OK;
    }

private:
    // Only the input_server's: any program may make a port of that name.
    static port_id port()
    {
        const port_id p = find_port(InputPost::kPort);
        port_info at;
        team_info team;

        if (p < 0 || get_port_info(p, &at) != B_OK || get_team_info(at.team, &team) != B_OK)
        {
            return -1;
        }

        return std::string_view(team.args, strnlen(team.args, sizeof team.args))
                       .starts_with("/boot/system/servers/input_server")
                   ? p
                   : -1;
    }
};

class HaikuDesktop final : public Desktop
{
public:
    ~HaikuDesktop() override { close(); }

    std::string backend() const override { return "haiku"; }

    Permissions permissions() override { return {}; }

    // The screen saver is also what asks for the password; without one set, it only covers the screen.
    SessionState sessionState() override
    {
        if (!be_roster || !be_roster->IsRunning("application/x-vnd.Haiku-screenblanker"))
        {
            return SessionState::Active;
        }

        const char* home = std::getenv("HOME");
        BFile file((std::string(home ? home : "/boot/home") + "/config/settings/ScreenSaver_settings").c_str(),
                   B_READ_ONLY);
        BMessage settings;
        bool locks = true;

        if (file.InitCheck() != B_OK || settings.Unflatten(&file) != B_OK ||
            settings.FindBool("lockenable", &locks) != B_OK)
        {
            return SessionState::Locked;
        }

        return locks ? SessionState::Locked : SessionState::Active;
    }

    bool open(Scope scope, std::string* err) override
    {
        if (!BScreen().IsValid())
        {
            *err = "the screen cannot be read";
            return false;
        }

        if (scope == Scope::Control && !RemoteDevice::ready(err))
        {
            return false;
        }

        m_open = true;
        return true;
    }

    void close() override
    {
        stopCapture();
        releaseAll();
        m_open = false;
    }

    std::vector<Display> displays() override
    {
        if (!m_open)
        {
            return {};
        }

        const BRect r = BScreen().Frame();
        return { { "Screen", r.IntegerWidth() + 1, r.IntegerHeight() + 1, true } };
    }

    bool startCapture(int display, int maxFps, FrameSink sink, std::string* err) override
    {
        stopCapture();

        if (display != 0)
        {
            *err = "no such display";
            return false;
        }

        m_capturing = true;
        m_thread = std::thread(
            [this, maxFps, sink = std::move(sink)]
            {
                if (!grab(maxFps, sink) && m_ended)
                {
                    m_ended("capture");
                }
            });
        return true;
    }

    void stopCapture() override
    {
        m_capturing = false;

        if (!m_thread.joinable())
        {
            return;
        }

        if (m_thread.get_id() == std::this_thread::get_id())
        {
            m_thread.detach();
        }
        else
        {
            m_thread.join();
        }
    }

    bool inject(const InputEvent& e, std::string* err) override
    {
        if (e.kind == InputEvent::Kind::Text ? type(e.text) : send(e))
        {
            return true;
        }

        if (err)
        {
            *err = "Haiku did not take the input";
        }

        return false;
    }

    void releaseAll() override
    {
        const std::lock_guard lock(m_lock);
        m_held.release(
            [](const InputEvent& e)
            {
                InputPost p;
                return !post(e, &p) || RemoteDevice::send(p);
            });
    }

    void onEnded(EndedFn f) override { m_ended = std::move(f); }

private:
    // False when the screen changed its size or can't be read any more.
    bool grab(int fps, const FrameSink& sink)
    {
        const auto every = std::chrono::nanoseconds(1'000'000'000 / std::max(1, fps));
        const BRect frame = BScreen().Frame();
        BBitmap bitmap(frame.OffsetToCopy(B_ORIGIN), B_RGB32);

        if (bitmap.InitCheck() != B_OK)
        {
            return false;
        }

        std::vector<std::uint8_t> before;
        for (auto due = Clock::now(); m_capturing; std::this_thread::sleep_until(due))
        {
            due = std::max(due + every, Clock::now());

            BScreen screen;
            if (screen.Frame() != frame || screen.ReadBitmap(&bitmap, true) != B_OK)
            {
                return false;
            }

            const auto* bits = static_cast<const std::uint8_t*>(bitmap.Bits());
            const std::size_t size = std::size_t(bitmap.BitsLength());

            if (before.size() == size && std::memcmp(before.data(), bits, size) == 0)
            {
                continue;
            }

            before.assign(bits, bits + size);
            Frame f;
            f.captured = Clock::now();
            auto p = std::make_shared<Picture>(frame.IntegerWidth() + 1, frame.IntegerHeight() + 1);
            Pixels::copy(bits, bitmap.BytesPerRow(), p.get(), { 0, 0, p->width(), p->height() });
            f.image = std::move(p);
            sink(std::move(f));
        }

        return true;
    }

    static bool post(const InputEvent& e, InputPost* p)
    {
        static constexpr std::uint32_t kButtons[] =
        {
            B_PRIMARY_MOUSE_BUTTON, B_SECONDARY_MOUSE_BUTTON, B_TERTIARY_MOUSE_BUTTON, 8, 16
        }; // as fleet::MouseButton

        p->down = e.down;

        switch (e.kind)
        {
        case InputEvent::Kind::Move:
            p->kind = InputPost::Move;
            p->x = float(e.x);
            p->y = float(e.y);
            return true;
        case InputEvent::Kind::Scroll:
            p->kind = InputPost::Scroll;
            p->x = float(WheelNotches::of(e.dx));
            p->y = float(WheelNotches::of(e.dy));
            return true;
        case InputEvent::Kind::Button:
            p->kind = InputPost::Button;

            if (std::size_t(e.button) >= std::size(kButtons))
            {
                return false;
            }

            p->button = kButtons[std::size_t(e.button)];
            return true;
        case InputEvent::Kind::Key:
        {
            const auto key = KeyMap::haikuKey(e.usage);
            p->kind = InputPost::Key;
            p->key = key.value_or(0);
            p->locks = modifiers() & (B_CAPS_LOCK | B_NUM_LOCK | B_SCROLL_LOCK);
            return key.has_value();
        }
        case InputEvent::Kind::Text:
            break;
        }

        return false;
    }

    bool send(const InputEvent& e)
    {
        const std::lock_guard lock(m_lock);

        InputPost p;
        if (!post(e, &p) || !RemoteDevice::send(p))
        {
            return false;
        }

        m_held.note(e);
        return true;
    }

    // One character at a time: the first byte says how many it has.
    static bool type(const std::string& text)
    {
        for (std::size_t i = 0; i < text.size();)
        {
            const auto c = static_cast<unsigned char>(text[i]);
            const std::size_t n = std::min<std::size_t>(c < 0x80   ? 1
                                                        : c < 0xE0 ? 2
                                                        : c < 0xF0 ? 3
                                                                   : 4,
                                                        text.size() - i);
            InputPost p;
            p.kind = InputPost::Text;
            std::memcpy(p.text, text.data() + i, n);

            if (c == '\r')
            {
                p.text[0] = '\n';
            }

            if (!RemoteDevice::send(p))
            {
                return false;
            }

            i += n;
        }

        return true;
    }

    std::mutex m_lock;
    HeldInput m_held;
    std::atomic<bool> m_open{ false }, m_capturing{ false };
    std::thread m_thread;
    EndedFn m_ended;
};

} // namespace

std::unique_ptr<Desktop> Backends::unattended()
{
    return std::make_unique<UnsupportedDesktop>("unsupported: Haiku has no sign-in screen");
}

std::unique_ptr<Desktop> Backends::make(const std::string&)
{
    if (!be_app)
    {
        return std::make_unique<UnsupportedDesktop>("unsupported: no graphical session");
    }

    return std::make_unique<HaikuDesktop>();
}

} // namespace updraft::desk
