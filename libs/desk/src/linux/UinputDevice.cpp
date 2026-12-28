#include "UinputDevice.h"

#include "updraft/desk/KeyMap.h"
#include "updraft/desk/WheelNotches.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <string_view>

#ifdef __linux__
#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <linux/uinput.h>
#include <sys/ioctl.h>
#include <unistd.h>
#endif

namespace updraft::desk
{

namespace
{

// linux/input-event-codes.h, named here so that events() is tested on every system
constexpr std::uint16_t kSyn = 0;
constexpr std::uint16_t kKey = 1;
constexpr std::uint16_t kRel = 2;
constexpr std::uint16_t kAbs = 3;
constexpr std::uint16_t kHWheel = 6;
constexpr std::uint16_t kWheel = 8;
constexpr std::uint16_t kWheelFine = 0x0b;
constexpr std::uint16_t kHWheelFine = 0x0c;
constexpr std::uint16_t kButtons[] =
{
    0x110, 0x111, 0x112, 0x113, 0x114
}; // left, right, middle, side (back), extra (forward)
constexpr int kNotch = 120;

}

std::vector<UinputDevice::Event> UinputDevice::events(const InputEvent& e)
{
    std::vector<Event> out;

    switch (e.kind)
    {
    case InputEvent::Kind::Move:
        for (const auto& [axis, at] : { std::pair{ std::uint16_t(0), e.x }, { std::uint16_t(1), e.y } })
        {
            out.push_back({ kAbs, axis, int(std::lround(std::clamp(at, 0.0, 1.0) * kMost)) });
        }

        break;
    case InputEvent::Kind::Button:
        addButton(e, &out);
        break;
    case InputEvent::Kind::Scroll:
    {
        const auto wheel = [&out](double lines, std::uint16_t whole, std::uint16_t fine, int sign)
        {
            const int units = int(std::lround(WheelNotches::of(lines) * kNotch)) * sign;

            if (units == 0)
            {
                return;
            }

            out.push_back({ kRel, fine, units });

            if (units / kNotch != 0)
            {
                out.push_back({ kRel, whole, units / kNotch });
            }
        };

        wheel(e.dy, kWheel, kWheelFine, -1);
        wheel(e.dx, kHWheel, kHWheelFine, 1);
        break;
    }
    case InputEvent::Kind::Key:
        if (const auto code = KeyMap::evdev(e.usage))
        {
            out.push_back({ kKey, *code, e.down });
        }

        break;
    case InputEvent::Kind::Text:
        break; // which key makes a character only the desktop knows
    }

    if (!out.empty())
    {
        out.push_back({ kSyn, 0, 0 });
    }

    return out;
}

void UinputDevice::addButton(const InputEvent& e, std::vector<Event>* out)
{
    static constexpr MouseButton order[] =
    {
        MouseButton::Left, MouseButton::Right, MouseButton::Middle, MouseButton::Back, MouseButton::Forward
    };

    for (std::size_t i = 0; i < std::size(order); ++i)
    {
        if (order[i] == e.button)
        {
            out->push_back({ kKey, kButtons[i], e.down });
        }
    }
}

std::pair<double, double> UinputDevice::place(const std::vector<std::pair<int, int>>& sizes, const InputEvent& e)
{
    if (e.display < 0 || std::size_t(e.display) >= sizes.size() || sizes.size() == 1)
    {
        return { e.x, e.y };
    }

    double all = 0;
    double left = 0;
    double tall = 1;

    for (std::size_t i = 0; i < sizes.size(); ++i)
    {
        if (int(i) < e.display)
        {
            left += sizes[i].first;
        }

        all += sizes[i].first;
        tall = std::max(tall, double(sizes[i].second));
    }

    const auto& [w, h] = sizes[std::size_t(e.display)];

    return { (left + e.x * w) / std::max(1.0, all), e.y * h / tall };
}

#ifdef __linux__

bool UinputDevice::open(std::string* why)
{
    if (m_fd >= 0)
    {
        return true;
    }

    const int fd = ::open("/dev/uinput", O_WRONLY | O_NONBLOCK | O_CLOEXEC);

    if (fd < 0)
    {
        *why = std::string("the kernel's own keyboard and mouse can't be used (uinput: ") + std::strerror(errno) + ")";

        return false;
    }

    bool ok = true;

    const auto allow = [&](unsigned long kind, int code)
    {
        ok = ::ioctl(fd, kind, code) >= 0 && ok;
    };

    for (const int type : { EV_KEY, EV_REL, EV_ABS })
    {
        allow(UI_SET_EVBIT, type);
    }

    for (std::uint32_t usage = 0; usage < 256; ++usage)
    {
        if (const auto code = KeyMap::evdev(std::uint16_t(usage)))
        {
            allow(UI_SET_KEYBIT, *code);
        }
    }

    for (const std::uint16_t b : kButtons)
    {
        allow(UI_SET_KEYBIT, b);
    }

    for (const std::uint16_t r : { kWheel, kHWheel, kWheelFine, kHWheelFine })
    {
        allow(UI_SET_RELBIT, r);
    }

    for (const int axis : { ABS_X, ABS_Y })
    {
        uinput_abs_setup a{};
        a.code = std::uint16_t(axis);
        a.absinfo.maximum = kMost;

        ok = ::ioctl(fd, UI_ABS_SETUP, &a) >= 0 && ok;
    }

    uinput_setup s{};
    s.id.bustype = BUS_VIRTUAL;

    std::strncpy(s.name, "Updraft remote control", sizeof s.name - 1);

    if (!ok || ::ioctl(fd, UI_DEV_SETUP, &s) < 0 || ::ioctl(fd, UI_DEV_CREATE) < 0)
    {
        *why = std::string("the kernel's own keyboard and mouse can't be used: ") + std::strerror(errno);

        ::close(fd);
        return false;
    }

    m_fd = fd;
    return true;
}

void UinputDevice::close()
{
    if (m_fd < 0)
    {
        return;
    }

    ::ioctl(m_fd, UI_DEV_DESTROY);
    ::close(m_fd);
    m_fd = -1;
}

bool UinputDevice::send(const InputEvent& e, std::string* why)
{
    const std::vector<Event> all = events(e);

    if (all.empty())
    {
        *why = "this can't be typed here";

        return false;
    }

    std::vector<input_event> raw;

    for (const Event& v : all)
    {
        input_event i{};
        i.type = v.type;
        i.code = v.code;
        i.value = v.value;

        raw.push_back(i);
    }

    const auto size = ssize_t(raw.size() * sizeof(input_event));
    if (::write(m_fd, raw.data(), std::size_t(size)) == size)
    {
        return true;
    }

    *why = "the kernel refused the input";

    return false;
}

#endif

} // namespace updraft::desk
