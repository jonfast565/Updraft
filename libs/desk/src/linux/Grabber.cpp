#include "Grabber.h"

#include "updraft/desk/Pixels.h"
#include "updraft/desk/PointerPack.h"

#include <X11/XKBlib.h>
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <X11/extensions/XShm.h>
#include <X11/extensions/XTest.h>
#include <X11/extensions/Xfixes.h>
#include <X11/keysym.h>
#ifdef UPDRAFT_DESK_XDAMAGE
#include <X11/extensions/Xdamage.h>
#endif
#ifdef UPDRAFT_DESK_XRANDR
#include <X11/extensions/Xrandr.h>
#endif
#ifdef UPDRAFT_DESK_XI
#include <X11/extensions/XInput.h>
#include <X11/extensions/XInput2.h>
#endif
#include <sys/ipc.h>
#include <sys/shm.h>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>
#include <thread>

namespace updraft::desk
{

bool Grabber::ready()
{
    if (!m_x || !XShmQueryExtension(m_x.d))
    {
        return false;
    }

    m_image.emplace(m_x, m_monitor.width, m_monitor.height);

#ifdef UPDRAFT_DESK_XDAMAGE
    int error = 0;
    if (XDamageQueryExtension(m_x.d, &m_damageEvent, &error))
    {
        m_damage = XDamageCreate(m_x.d, m_x.root(), XDamageReportNonEmpty);
    }
#endif

    return m_image->ok();
}

bool Grabber::run(const std::atomic<bool>& on)
{
    const auto every = std::chrono::nanoseconds(1'000'000'000 / m_fps);
    auto due = Clock::now();
    bool first = true;
    while (on)
    {
        due = std::max(due + every, Clock::now());

        Frame frame;
        frame.captured = Clock::now();
        const bool any = changed(&frame.dirty);

        if (m_apart)
        {
            tellPointer();
        }

        const bool isNew = any || (!m_apart && movePointer(&frame.dirty)) || first;

        if (first)
        {
            frame.dirty.clear();
        }

        if (isNew && !show(std::move(frame)))
        {
            return false;
        }

        first = false;
        std::this_thread::sleep_until(due);
    }

    return true;
}

bool Grabber::show(Frame frame)
{
    if (!m_image->grab(m_monitor.x, m_monitor.y))
    {
        return false;
    }

    auto picture = std::make_shared<Picture>(m_monitor.width, m_monitor.height);

    Pixels::copy(m_image->data(), m_image->stride(), picture.get(), { 0, 0, picture->width(), picture->height() });

    if (!m_apart)
    {
        Pixels::drawPointer(picture.get(), m_pointer, m_pointerX, m_pointerY);
    }

    frame.image = std::move(picture);
    m_sink(std::move(frame));
    return true;
}

bool Grabber::changed(std::vector<Rect>* dirty)
{
#ifdef UPDRAFT_DESK_XDAMAGE
    if (m_damage)
    {
        bool any = false;

        while (XPending(m_x.d))
        {
            XEvent event;

            XNextEvent(m_x.d, &event);
            any = any || event.type == m_damageEvent + XDamageNotify;
        }

        if (!any)
        {
            return false;
        }

        const XserverRegion region = XFixesCreateRegion(m_x.d, nullptr, 0);

        XDamageSubtract(m_x.d, m_damage, 0, region);

        int n = 0;
        if (XRectangle* rectangle = XFixesFetchRegion(m_x.d, region, &n))
        {
            for (int i = 0; i < n; ++i)
            {
                dirty->push_back(
                {
                    rectangle[i].x - m_monitor.x, rectangle[i].y - m_monitor.y, rectangle[i].width, rectangle[i].height
                });
            }

            XFree(rectangle);
        }

        XFixesDestroyRegion(m_x.d, region);

        if (m_apart)
        {
            return true;
        }

        // the pointer is drawn by us: both its places count as changed
        const Rect was{ m_pointerX, m_pointerY, m_pointer.width, m_pointer.height };

        dirty->push_back(was);
        readPointer();
        dirty->push_back({ m_pointerX, m_pointerY, m_pointer.width, m_pointer.height });
        return true;
    }
#endif

    if (!m_apart)
    {
        readPointer();
    }

    dirty->clear();
    return true;
}

void Grabber::tellPointer()
{
    const unsigned long serial = m_pointerSerial;

    readPointer();

    const int x = m_pointerX + m_hotX;
    const int y = m_pointerY + m_hotY;
    const bool here = x >= 0 && y >= 0 && x < m_monitor.width && y < m_monitor.height;

    m_apart.tell(here, x, y, m_monitor.width, m_monitor.height,
                 serial == m_pointerSerial ? nullptr : PointerPack::look(m_pointer, m_hotX, m_hotY));
}

bool Grabber::movePointer(std::vector<Rect>* dirty)
{
    const Rect was{ m_pointerX, m_pointerY, m_pointer.width, m_pointer.height };
    const unsigned long serial = m_pointerSerial;

    readPointer();

    if (was.x == m_pointerX && was.y == m_pointerY && serial == m_pointerSerial)
    {
        return false;
    }

    *dirty =
    {
        was,
        {
            m_pointerX,
            m_pointerY,
            m_pointer.width,
            m_pointer.height
        }
    };

    return true;
}

void Grabber::readPointer()
{
    XFixesCursorImage* image = XFixesGetCursorImage(m_x.d);

    if (!image)
    {
        return;
    }

    m_pointerX = image->x - image->xhot - m_monitor.x;
    m_pointerY = image->y - image->yhot - m_monitor.y;

    if (image->cursor_serial != m_pointerSerial)
    {
        m_pointerSerial = image->cursor_serial;
        m_pointer.width = image->width;
        m_pointer.height = image->height;
        m_hotX = image->xhot;
        m_hotY = image->yhot;
        m_pointer.argb.assign(image->pixels,
                              image->pixels + std::size_t(image->width) * image->height); // longs with 32 bits used
    }

    XFree(image);
}

} // namespace updraft::desk
