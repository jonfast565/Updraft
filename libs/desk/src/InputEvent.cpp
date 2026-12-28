#include "updraft/desk/InputEvent.h"

namespace updraft::desk
{

InputEvent InputEvent::move(int display, double x, double y)
{
    InputEvent event;
    event.display = display;
    event.x = x;
    event.y = y;

    return event;
}

InputEvent InputEvent::press(MouseButton b, bool down)
{
    InputEvent event;
    event.kind = Kind::Button;
    event.button = b;
    event.down = down;

    return event;
}

InputEvent InputEvent::key(std::uint16_t usage, bool down)
{
    InputEvent event;
    event.kind = Kind::Key;
    event.usage = usage;
    event.down = down;

    return event;
}

InputEvent InputEvent::scroll(double dx, double dy)
{
    InputEvent event;
    event.kind = Kind::Scroll;
    event.dx = dx;
    event.dy = dy;

    return event;
}

InputEvent InputEvent::type(std::string utf8)
{
    InputEvent event;
    event.kind = Kind::Text;
    event.text = std::move(utf8);

    return event;
}

} // namespace updraft::desk
