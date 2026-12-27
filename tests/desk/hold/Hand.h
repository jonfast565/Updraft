#pragma once
// A made-up person's keyboard and mouse: devices of the kernel's own (/dev/uinput), and the nodes under which everybody else reads them.
#include <cerrno>
#include <chrono>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <thread>

#include <fcntl.h>
#include <linux/uinput.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <sys/sysmacros.h>
#include <unistd.h>

namespace holdtest
{

class Hand
{
public:
    // Its node goes into `folder`; nothing else in there is a real device. ok() is false where the kernel or the rights lack for it.
    Hand(const std::string& name, bool keyboard, const std::filesystem::path& folder)
    {
        m_fd = ::open("/dev/uinput", O_WRONLY | O_NONBLOCK | O_CLOEXEC);

        if (m_fd < 0)
        {
            return;
        }

        ::ioctl(m_fd, UI_SET_EVBIT, EV_KEY);

        if (keyboard)
        {
            for (int k = KEY_ESC; k <= KEY_MICMUTE; ++k)
            {
                ::ioctl(m_fd, UI_SET_KEYBIT, k);
            }
        }
        else
        {
            ::ioctl(m_fd, UI_SET_EVBIT, EV_REL);

            for (const int b : { BTN_LEFT, BTN_RIGHT, BTN_MIDDLE })
            {
                ::ioctl(m_fd, UI_SET_KEYBIT, b);
            }

            for (const int r : { REL_X, REL_Y, REL_WHEEL })
            {
                ::ioctl(m_fd, UI_SET_RELBIT, r);
            }
        }

        uinput_setup s{};
        s.id.bustype = BUS_USB;
        std::strncpy(s.name, name.c_str(), sizeof s.name - 1);
        char sys[64] = {};

        if (::ioctl(m_fd, UI_DEV_SETUP, &s) < 0 || ::ioctl(m_fd, UI_DEV_CREATE) < 0 ||
            ::ioctl(m_fd, UI_GET_SYSNAME(sizeof sys), sys) < 0)
        {
            return;
        }

        for (const auto& f : std::filesystem::directory_iterator(std::string("/sys/devices/virtual/input/") + sys))
        {
            const std::string event = f.path().filename().string();

            if (event.rfind("event", 0) != 0)
            {
                continue;
            }

            unsigned major = 0, minor = 0;
            char colon = 0;
            std::ifstream(f.path() / "dev") >> major >> colon >> minor;
            node = (folder / event).string();
            ::unlink(node.c_str());
            m_ok = ::mknod(node.c_str(), S_IFCHR | 0600, makedev(major, minor)) == 0;
        }
    }

    ~Hand()
    {
        if (m_fd >= 0)
        {
            ::close(m_fd);
        }

        if (m_ok)
        {
            ::unlink(node.c_str());
        }
    }

    Hand(const Hand&) = delete;

    bool ok() const { return m_ok; }

    void key(int code, bool down) const
    {
        say(EV_KEY, code, down);
        say(EV_SYN, SYN_REPORT, 0);
    }

    void press(int code) const
    {
        key(code, true);
        key(code, false);
    }

    void move(int dx, int dy) const
    {
        say(EV_REL, REL_X, dx);
        say(EV_REL, REL_Y, dy);
        say(EV_SYN, SYN_REPORT, 0);
    }

    std::string node;

private:
    void say(int type, int code, int value) const
    {
        input_event e{};
        e.type = std::uint16_t(type);
        e.code = std::uint16_t(code);
        e.value = value;

        if (::write(m_fd, &e, sizeof e) != sizeof e)
        {
            std::perror("uinput");
        }
    }

    int m_fd = -1;
    bool m_ok = false;
};

// Everybody else: what still arrives at a device.
class Ear
{
public:
    explicit Ear(const std::string& node)
        : m_fd(::open(node.c_str(), O_RDONLY | O_NONBLOCK | O_CLOEXEC))
    {}

    ~Ear() { ::close(m_fd); }

    int heard() // events since the last call
    {
        std::this_thread::sleep_for(std::chrono::milliseconds(30));
        input_event e[64];
        int n = 0;

        for (ssize_t got; (got = ::read(m_fd, e, sizeof e)) > 0;)
        {
            n += int(std::size_t(got) / sizeof e[0]);
        }

        return n;
    }

private:
    int m_fd;
};

} // namespace holdtest
