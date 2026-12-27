#include "EvdevHold.h"

#include <cerrno>
#include <filesystem>

#include <fcntl.h>
#include <linux/input.h>
#include <poll.h>
#include <sys/ioctl.h>
#include <unistd.h>

namespace updraft::desk
{

namespace
{

constexpr std::size_t kLong = 8 * sizeof(unsigned long);

struct Bits
{
    unsigned long words[KEY_MAX / kLong + 1] = {};

    bool has(int code) const { return (words[std::size_t(code) / kLong] >> (std::size_t(code) % kLong)) & 1; }

    bool any() const
    {
        for (const unsigned long w : words)
        {
            if (w)
            {
                return true;
            }
        }

        return false;
    }
};

}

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
        m_thread = std::thread(
            [this]
            {
                run();
            });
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
        { // and what was plugged in since
            looked = Clock::now();
            grab();
        }

        std::vector<pollfd> all;

        for (const auto& [path, d] : m_devices)
        {
            all.push_back({ d.fd, POLLIN, 0 });
        }

        ::poll(all.data(), nfds_t(all.size()), 50);

        for (const pollfd& p : all)
        {
            if (p.revents && !read(p.fd))
            {
                break;
            }
        }
    }

    drop();
}

// All or none: a mouse alone would lock somebody out who has no Escape to press. The release of a key that is down would be lost, so none may be.
bool EvdevHold::grab()
{
    namespace fs = std::filesystem;
    std::map<std::string, Device> found;
    bool keyboard = false, down = false;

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
    input_event e[32];
    ssize_t n = 0;

    while ((n = ::read(fd, e, sizeof e)) > 0)
    {
        for (std::size_t i = 0; i < std::size_t(n) / sizeof e[0]; ++i)
        {
            if (e[i].type != EV_KEY || e[i].value == 2)
            {
                continue; // 2: it repeats
            }

            if (m_state.key(e[i].code, e[i].code == KEY_ESC, e[i].value == 1) != LocalHold::Answer::Out)
            {
                continue;
            }

            drop();
            m_out();
            return false;
        }
    }

    if (n < 0 && errno == EAGAIN)
    {
        return true;
    }

    for (auto it = m_devices.begin(); it != m_devices.end(); ++it)
    { // unplugged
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
