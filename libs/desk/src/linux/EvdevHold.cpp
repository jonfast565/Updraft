#include "EvdevHold.h"

#include "Bits.h"
#include "updraft/desk/LocalInput.h"

#include <algorithm>
#include <cerrno>
#include <filesystem>
#include <fcntl.h>
#include <linux/input.h>
#include <poll.h>
#include <sys/ioctl.h>
#include <unistd.h>
#include <vector>

namespace updraft::desk
{

EvdevHold::EvdevHold(std::function<void()> out, std::string folder)
    : m_out(std::move(out)),
      m_folder(std::move(folder))
{}

EvdevHold::Kind EvdevHold::kindOf(const std::string& name, bool escape, bool leftButton, bool touch)
{
    if (name == "Updraft remote control")
    {
        return Kind::Neither;
    }

    return escape                ? Kind::Keyboard
           : leftButton || touch ? Kind::Pointer
                                 : Kind::Neither; // not a power button, a lid or a headset's
}

EvdevHold::Kind EvdevHold::look(int fd)
{
    char name[256] = {};
    Bits keys;

    if (::ioctl(fd, EVIOCGNAME(sizeof name - 1), name) < 0 ||
        ::ioctl(fd, EVIOCGBIT(EV_KEY, sizeof keys.words), keys.words) < 0)
    {
        return Kind::Neither;
    }

    return kindOf(name, keys.has(KEY_ESC), keys.has(BTN_LEFT), keys.has(BTN_TOUCH));
}

bool EvdevHold::anyDown(int fd)
{
    Bits down;

    return ::ioctl(fd, EVIOCGKEY(sizeof down.words), down.words) >= 0 && down.any();
}

LocalInput EvdevHold::hold(bool on)
{
    m_state.set(on);

    if (on && !m_thread.joinable())
    {
        m_on = true;

        const auto work = [this]
        {
            run();
        };

        m_thread = std::thread(work);
    }

    if (!on)
    {
        stop();
    }

    return m_now;
}

void EvdevHold::stop()
{
    m_on = false;
    m_state.set(false);

    if (m_thread.joinable())
    {
        m_thread.join();
    }
}

void EvdevHold::run()
{
    Clock::time_point looked{};
    while (m_on)
    {
        if (!m_state.on())
        {
            drop(); // nobody renewed it
        }
        else if (Clock::now() - looked > std::chrono::milliseconds(500))
        {
            // and what was plugged in since
            looked = Clock::now();
            grab();
        }

        readAll();
    }

    drop();
}

void EvdevHold::readAll()
{
    std::vector<pollfd> all;

    for (const auto& [path, device] : m_devices)
    {
        all.push_back({ device.fd, POLLIN, 0 });
    }

    ::poll(all.data(), nfds_t(all.size()), 50);

    for (const pollfd& one : all)
    {
        if (one.revents && !read(one.fd))
        {
            return;
        }
    }
}

// All or none: a mouse alone would lock somebody out who has no Escape to press. The release of a key that is down
// would be lost, so none may be.
bool EvdevHold::grab()
{
    namespace fs = std::filesystem;

    std::map<std::string, Device> found;
    bool keyboard = false;
    bool down = false;

    std::error_code ec;
    for (const auto& f : fs::directory_iterator(m_folder, ec))
    {
        const std::string path = f.path().string();

        if (f.path().filename().string().rfind("event", 0) != 0)
        {
            continue;
        }

        if (const auto known = m_devices.find(path); known != m_devices.end())
        {
            keyboard |= known->second.kind == Kind::Keyboard;
            continue;
        }

        const int fd = ::open(path.c_str(), O_RDONLY | O_NONBLOCK | O_CLOEXEC);

        if (fd < 0)
        {
            continue;
        }

        const Kind kind = look(fd);

        if (kind == Kind::Neither)
        {
            ::close(fd);
            continue;
        }

        found[path] = { fd, kind };
        keyboard |= kind == Kind::Keyboard;
        down |= anyDown(fd);
    }

    bool ok = keyboard && !down;

    for (auto& [path, d] : found)
    {
        ok = ok && ::ioctl(d.fd, EVIOCGRAB, 1) == 0;

        if (ok && anyDown(d.fd))
        {
            ok = false;
            down = true;
        } // pressed at this very moment
    }

    if (ok)
    {
        m_devices.merge(found);
    }

    for (const auto& [path, d] : found)
    {
        ::close(d.fd); // gives a grabbed one back, too
    }

    if (!ok && !down)
    {
        drop();
    }

    if (m_devices.empty())
    {
        m_now = down ? LocalInput::Free : LocalInput::Cannot;
    }
    else
    {
        m_now = LocalInput::Held;
    }

    return ok;
}

void EvdevHold::drop()
{
    for (const auto& [path, d] : m_devices)
    {
        ::close(d.fd);
    }

    m_devices.clear();
    m_now = LocalInput::Free;
}

// False: everything was given back, so nothing else is read.
bool EvdevHold::read(int fd)
{
    // 2: it repeats
    const auto letsGo = [this](const input_event& event)
    {
        return event.type == EV_KEY && event.value != 2 &&
               m_state.key(event.code, event.code == KEY_ESC, event.value == 1) == LocalHold::Answer::Out;
    };

    input_event events[32];
    ssize_t bytes = 0;

    while ((bytes = ::read(fd, events, sizeof events)) > 0)
    {
        if (std::any_of(events, events + std::size_t(bytes) / sizeof events[0], letsGo))
        {
            drop();
            m_out();
            return false;
        }
    }

    if (bytes < 0 && errno == EAGAIN)
    {
        return true;
    }

    for (auto it = m_devices.begin(); it != m_devices.end(); ++it)
    {
        // unplugged
        if (it->second.fd != fd)
        {
            continue;
        }

        ::close(fd);
        m_devices.erase(it);
        break;
    }

    return true;
}

} // namespace updraft::desk
