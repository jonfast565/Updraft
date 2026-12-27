#include "updraft/desk/InputEvent.h"

namespace updraft::desk
{

InputEvent InputEvent::move(int display, double x, double y)
{
    InputEvent e;
    e.display = display;
    e.x = x;
    e.y = y;
    return e;
}

InputEvent InputEvent::press(MouseButton b, bool down)
{
    InputEvent e;
    e.kind = Kind::Button;
    e.button = b;
    e.down = down;
    return e;
}

InputEvent InputEvent::key(std::uint16_t usage, bool down)
{
    InputEvent e;
    e.kind = Kind::Key;
    e.usage = usage;
    e.down = down;
    return e;
}

InputEvent InputEvent::scroll(double dx, double dy)
{
    InputEvent e;
    e.kind = Kind::Scroll;
    e.dx = dx;
    e.dy = dy;
    return e;
}

InputEvent InputEvent::type(std::string utf8)
{
    InputEvent e;
    e.kind = Kind::Text;
    e.text = std::move(utf8);
    return e;
}

} // namespace updraft::desk
