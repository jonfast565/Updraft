#pragma once
#include "updraft/desk/Export.h"
#include "updraft/fleet/DesktopGrant.h"
#include "updraft/fleet/Keys.h"

#include <chrono>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace updraft::desk
{

using Clock = std::chrono::steady_clock;
using Scope = fleet::DesktopGrant::Scope;
using fleet::MouseButton;

struct UPDRAFT_DESK_EXPORT Rect
{
    int x = 0, y = 0, width = 0, height = 0;

    bool empty() const { return width <= 0 || height <= 0; }

    Rect clipped(int w, int h) const;
};

struct Display
{
    std::string name;
    int width = 0, height = 0; // pixels
    bool primary = false;
};

// Pixels in BGRA, 8 bits each, rows from the top. `native` is the platform's own surface when there is one (a
// CVPixelBuffer on macOS), so an encoder on the same platform need not read the pixels.
class UPDRAFT_DESK_EXPORT Image
{
public:
    virtual ~Image() = default;
    virtual int width() const = 0;
    virtual int height() const = 0;
    virtual int stride() const = 0;                 // bytes from one row to the next
    virtual const std::uint8_t* pixels() const = 0; // valid while the image lives

    virtual void* native() const { return nullptr; }
};

using ImagePtr = std::shared_ptr<const Image>;

// An image in memory.
class UPDRAFT_DESK_EXPORT Picture final : public Image
{
public:
    Picture(int width, int height)
        : m_width(width),
          m_height(height),
          m_data(std::size_t(width) * std::size_t(height) * 4)
    {}

    int width() const override { return m_width; }

    int height() const override { return m_height; }

    int stride() const override { return m_width * 4; }

    const std::uint8_t* pixels() const override { return m_data.data(); }

    std::uint8_t* data() { return m_data.data(); }

    static std::shared_ptr<Picture> scaled(const Image& from, int width, int height);

private:
    int m_width, m_height;
    std::vector<std::uint8_t> m_data;
};

// The mouse pointer by itself, where a desktop tells of it apart from the screen (Desktop::pointerApart).
struct Pointer
{
    struct Look
    {
        ImagePtr image;         // its alpha counts, and the colours are multiplied by it
        int hotX = 0, hotY = 0; // the pixel that points
    };

    bool visible = false;
    double x = 0, y = 0;              // what it points at: 0..1 of the display that is captured
    std::shared_ptr<const Look> look; // null: as before
};

// One captured picture of a display, the pointer drawn in unless it is told of apart.
struct Frame
{
    ImagePtr image;
    std::vector<Rect> dirty; // what changed since the frame before; empty = it may be anything
    Clock::time_point captured{};
};

// One piece of mouse or keyboard input. Positions are 0..1 of the display; keys are USB HID usages.
struct UPDRAFT_DESK_EXPORT InputEvent
{
    enum class Kind : std::uint8_t
    {
        Move = 1,
        Button,
        Scroll,
        Key,
        Text
    };
    Kind kind = Kind::Move;
    int display = 0;                        // Move
    double x = 0, y = 0;                    // Move
    MouseButton button = MouseButton::Left; // Button
    std::uint16_t usage = 0;                // Key
    bool down = false;                      // Button, Key
    double dx = 0, dy = 0;                  // Scroll, in lines; up and left are negative
    std::string text;                       // Text: UTF-8, typed whatever the keyboard layout

    static InputEvent move(int display, double x, double y);
    static InputEvent press(MouseButton b, bool down);
    static InputEvent key(std::uint16_t usage, bool down);
    static InputEvent scroll(double dx, double dy);
    static InputEvent type(std::string utf8);
};

// A scroll is told in lines, and a wheel turns in notches of three. Where a system takes whole notches only, the rest waits for the next.
class WheelNotches
{
public:
    static constexpr double kLines = 3;

    static double of(double lines) { return lines / kLines; }

    int add(double lines)
    {
        m_kept += lines;
        const int whole = int(m_kept / kLines);
        m_kept -= whole * kLines;
        return whole;
    }

private:
    double m_kept = 0;
};

// What this desktop can do now, for whom it runs as. An empty reason means it is possible.
struct Permissions
{
    std::string view, control; // why not: "unsupported...", in words for the person
    bool canAsk = true;        // open() can still get the system to ask the person
    bool localInput = false;   // the person's own mouse and keyboard use can be told from ours
};

// The person's own mouse and keyboard while somebody else controls the desktop. Cannot: this system does not let us, or could not.
enum class LocalInput
{
    Free,
    Held,
    Cannot
};

// Who is at the screen. Only Active is ever captured or controlled.
enum class SessionState
{
    Active,
    Secure,
    Locked,
    NoUser,
    Unknown
}; // Secure: Windows' UAC prompt

struct UPDRAFT_DESK_EXPORT SessionStates
{
    static std::string name(SessionState s);
};

} // namespace updraft::desk
