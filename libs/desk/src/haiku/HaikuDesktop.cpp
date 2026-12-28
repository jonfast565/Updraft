// Haiku: BScreen for the picture, and a device of our own in the input_server for input. Haiku asks nobody, so
// Updraft's own consent is the only gate, as on X11.
#include "HaikuDesktop.h"

#include "InputPost.h"
#include "RemoteDevice.h"
#include "updraft/desk/KeyMap.h"
#include "updraft/desk/Pixels.h"
#include "updraft/desk/WheelNotches.h"

#include <Application.h>
#include <Bitmap.h>
#include <File.h>
#include <InterfaceDefs.h>
#include <Message.h>
#include <Roster.h>
#include <Screen.h>
#include <View.h>
#include <algorithm>
#include <cstring>
#include <mutex>
#include <thread>
#include <map>
#include <cstdlib>

namespace updraft::desk
{

SessionState HaikuDesktop::sessionState()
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

bool HaikuDesktop::open(Scope scope, std::string* err)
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

std::vector<Display> HaikuDesktop::displays()
{
    if (!m_open)
    {
        return {};
    }

    const BRect rect = BScreen().Frame();

    return { { "Screen", rect.IntegerWidth() + 1, rect.IntegerHeight() + 1, true } };
}

bool HaikuDesktop::startCapture(int display, int maxFps, FrameSink sink, std::string* err)
{
    stopCapture();

    if (display != 0)
    {
        *err = "no such display";

        return false;
    }

    m_capturing = true;

    auto work = [this, maxFps, sink = std::move(sink)]
    {
        if (!grab(maxFps, sink) && m_ended)
        {
            m_ended("capture");
        }
    };

    m_thread = std::thread(std::move(work));
    return true;
}

void HaikuDesktop::stopCapture()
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

bool HaikuDesktop::inject(const InputEvent& e, std::string* err)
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

void HaikuDesktop::releaseAll()
{
    const std::lock_guard lock(m_lock);

    const auto version = [](const InputEvent& e)
    {
        InputPost inputPost;

        return !post(e, &inputPost) || RemoteDevice::send(inputPost);
    };

    m_held.release(version);
}

bool HaikuDesktop::grab(int fps, const FrameSink& sink)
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

        Frame otherFrame;
        otherFrame.captured = Clock::now();
        auto picture = std::make_shared<Picture>(frame.IntegerWidth() + 1, frame.IntegerHeight() + 1);

        Pixels::copy(bits, bitmap.BytesPerRow(), picture.get(), { 0, 0, picture->width(), picture->height() });
        otherFrame.image = std::move(picture);
        sink(std::move(otherFrame));
    }

    return true;
}

bool HaikuDesktop::post(const InputEvent& e, InputPost* p)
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

bool HaikuDesktop::send(const InputEvent& e)
{
    const std::lock_guard lock(m_lock);

    InputPost inputPost;
    if (!post(e, &inputPost) || !RemoteDevice::send(inputPost))
    {
        return false;
    }

    m_held.note(e);
    return true;
}

bool HaikuDesktop::type(const std::string& text)
{
    for (std::size_t i = 0; i < text.size();)
    {
        const auto c = static_cast<unsigned char>(text[i]);
        const std::size_t n = std::min<std::size_t>(c < 0x80 ? 1 : c < 0xE0 ? 2 : c < 0xF0 ? 3 : 4, text.size() - i);
        InputPost post;
        post.kind = InputPost::Text;

        std::memcpy(post.text, text.data() + i, n);

        if (c == '\r')
        {
            post.text[0] = '\n';
        }

        if (!RemoteDevice::send(post))
        {
            return false;
        }

        i += n;
    }

    return true;
}

} // namespace updraft::desk
