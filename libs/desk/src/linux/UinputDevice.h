// +--------------------------------------------------------------------------------------------------+
// | File:        UinputDevice.h                                                                      |
// | Description: A keyboard and a mouse of the kernel's own (/dev/uinput), so what is typed arrives  |
// |              like from real ones: at the console, the sign-in screen, in X11 and Wayland.        |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/desk/InputEvent.h"

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace updraft::desk
{

// A keyboard and a mouse of the kernel's own (/dev/uinput), so what is typed arrives like from real ones: at the
// console, the sign-in screen, in X11 and Wayland. Only root may. Keys go by position; which letter that is says the
// machine's own layout.
class UinputDevice
{
public:
    struct Event
    {
        std::uint16_t type;
        std::uint16_t code;
        std::int32_t value;
    };

    static constexpr int kMost = 65535; // the right and lower edge

    ~UinputDevice() { close(); }

    bool open(std::string* why);
    void close();

    bool isOpen() const { return m_fd >= 0; }

    // `x`, `y` in `e` are of all monitors together here (place()).
    bool send(const InputEvent& e, std::string* why);
    // What the kernel is told; empty: this can't be typed here.
    static std::vector<Event> events(const InputEvent& e);
    // A place on one monitor as a place on all of them, which stand side by side here (`widths`, `heights`).
    static std::pair<double, double> place(const std::vector<std::pair<int, int>>& sizes, const InputEvent& e);

private:
    static void addButton(const InputEvent& e, std::vector<Event>* out);

    int m_fd = -1;
};

} // namespace updraft::desk
