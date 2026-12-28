#include "ShmImage.h"

#include "Errors.h"
#include "X.h"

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
#include <cmath>
#include <cstring>

namespace updraft::desk
{

ShmImage::ShmImage(const X& x, int width, int height)
    : m_x(x)
{
    const int screen = DefaultScreen(x.d);

    m_image = XShmCreateImage(x.d, DefaultVisual(x.d, screen), unsigned(DefaultDepth(x.d, screen)), ZPixmap, nullptr,
                              &m_info, unsigned(width), unsigned(height));

    if (!m_image)
    {
        return;
    }

    // only the usual layout: 32 bits a pixel, blue first
    const bool usual =
        m_image->bits_per_pixel == 32 && m_image->byte_order == LSBFirst && m_image->red_mask == 0xFF0000;
    if (usual)
    {
        m_info.shmid =
            shmget(IPC_PRIVATE, std::size_t(m_image->bytes_per_line) * std::size_t(m_image->height), IPC_CREAT | 0600);
    }

    if (m_info.shmid < 0)
    {
        return;
    }

    void* at = shmat(m_info.shmid, nullptr, 0);
    if (at != reinterpret_cast<void*>(-1))
    {
        m_info.shmaddr = m_image->data = static_cast<char*>(at);
        m_info.readOnly = False;

        const int before = Errors::count();

        m_attached = XShmAttach(x.d, &m_info) != 0;
        XSync(x.d, False);
        m_attached = m_attached && Errors::count() == before;
    }

    shmctl(m_info.shmid, IPC_RMID, nullptr); // goes away with its last user, however we end
}

ShmImage::~ShmImage()
{
    if (m_attached)
    {
        XShmDetach(m_x.d, &m_info);
    }

    if (m_info.shmaddr)
    {
        shmdt(m_info.shmaddr);
    }

    if (m_image)
    {
        m_image->data = nullptr;
        XDestroyImage(m_image);
    }
}

} // namespace updraft::desk
