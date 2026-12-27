#include "KmsScreen.h"

#include "GlImport.h"

#include "updraft/base/Text.h"

#include <drm_fourcc.h>
#include <xf86drm.h>
#include <xf86drmMode.h>

#include <algorithm>
#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <filesystem>
#include <linux/dma-buf.h>
#include <optional>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <unistd.h>

namespace updraft::desk
{

namespace
{

constexpr int kKnowsHotspots = 6; // DRM_CLIENT_CAP_CURSOR_PLANE_HOTSPOT, which older headers lack

// A kernel object that is given back with its own call.
template <class T, void (*Free)(T*)>
struct Drop
{
    void operator()(T* p) const { Free(p); }
};

using Resources = std::unique_ptr<drmModeRes, Drop<drmModeRes, drmModeFreeResources>>;
using Crtc = std::unique_ptr<drmModeCrtc, Drop<drmModeCrtc, drmModeFreeCrtc>>;
using Connector = std::unique_ptr<drmModeConnector, Drop<drmModeConnector, drmModeFreeConnector>>;
using Encoder = std::unique_ptr<drmModeEncoder, Drop<drmModeEncoder, drmModeFreeEncoder>>;
using Planes = std::unique_ptr<drmModePlaneRes, Drop<drmModePlaneRes, drmModeFreePlaneResources>>;
using Plane = std::unique_ptr<drmModePlane, Drop<drmModePlane, drmModeFreePlane>>;
using Properties = std::unique_ptr<drmModeObjectProperties, Drop<drmModeObjectProperties, drmModeFreeObjectProperties>>;
using Property = std::unique_ptr<drmModePropertyRes, Drop<drmModePropertyRes, drmModeFreeProperty>>;
using Buffer = std::unique_ptr<drmModeFB2, Drop<drmModeFB2, drmModeFreeFB2>>;

struct Fd
{
    int fd = -1;

    ~Fd()
    {
        if (fd >= 0)
        {
            ::close(fd);
        }
    }
};

// Where a plane shows its buffer, in the monitor's pixels.
struct Shown
{
    std::uint32_t buffer = 0;
    int x = 0, y = 0;
    Rect part; // of the buffer
};

struct Monitor
{
    int card = -1; // which of m_cards
    std::uint32_t crtc = 0;
    std::string name;
    int width = 0, height = 0;
};

} // namespace

class KmsScreen::Impl
{
public:
    ~Impl()
    {
        for (const int fd : m_cards)
        {
            ::close(fd);
        }
    }

    bool open(std::string* why)
    {
        std::error_code ec;
        std::vector<std::string> paths;

        for (const auto& e : std::filesystem::directory_iterator("/dev/dri", ec))
        {
            if (e.path().filename().string().starts_with("card"))
            {
                paths.push_back(e.path().string());
            }
        }

        std::sort(paths.begin(), paths.end());

        for (const std::string& p : paths)
        {
            const int fd = ::open(p.c_str(), O_RDWR | O_CLOEXEC);

            if (fd < 0)
            {
                continue;
            }

            drmDropMaster(fd); // the first to open a card becomes its master, and a display server that starts must
            drmSetClientCap(fd, DRM_CLIENT_CAP_UNIVERSAL_PLANES, 1);
            drmSetClientCap(fd, DRM_CLIENT_CAP_ATOMIC, 1); // for where the pointer is; an old driver has none
            drmSetClientCap(fd, kKnowsHotspots,
                            1); // a virtual machine's card hides its pointer from who doesn't say this
            m_cards.push_back(fd);
        }

        if (m_cards.empty())
        {
            *why = "unsupported: there is no graphics card the system shows a screen with";
        }

        return !m_cards.empty();
    }

    const std::vector<Monitor>& monitors()
    {
        m_monitors.clear();

        for (std::size_t c = 0; c < m_cards.size(); ++c)
        {
            const Resources r(drmModeGetResources(m_cards[c]));
            for (int i = 0; r && i < r->count_connectors; ++i)
            {
                add(int(c), r->connectors[i]);
            }
        }

        return m_monitors;
    }

    std::shared_ptr<Picture> grab(int display, std::string* why, Pointer* apart)
    {
        if (display < 0 || std::size_t(display) >= monitors().size())
        {
            return nullptr;
        }

        const Monitor m = m_monitors[std::size_t(display)];
        const int fd = m_cards[std::size_t(m.card)];
        std::optional<Shown> primary, cursor;
        planes(fd, m.crtc, &primary, &cursor);

        if (!primary)
        {
            return nullptr;
        }

        auto out = std::make_shared<Picture>(m.width, m.height);
        std::memset(out->data(), 0, std::size_t(out->stride()) * std::size_t(out->height()));
        const auto base = pixels(fd, primary->buffer, why);

        if (!base)
        {
            return nullptr;
        }

        lay(*base, *primary, out.get(), false);

        std::string ignored; // a pointer that can't be read is no reason to show nothing
        const auto c = cursor ? pixels(fd, cursor->buffer, &ignored) : nullptr;
        if (apart)
        {
            *apart = { c, cursor ? cursor->x : 0, cursor ? cursor->y : 0 };
        }
        else if (c)
        {
            lay(*c, *cursor, out.get(), true);
        }

        return out;
    }

private:
    void add(int card, std::uint32_t id)
    {
        const int fd = m_cards[std::size_t(card)];
        const Connector c(drmModeGetConnectorCurrent(fd, id));

        if (!c || c->connection != DRM_MODE_CONNECTED || !c->encoder_id)
        {
            return;
        }

        const Encoder e(drmModeGetEncoder(fd, c->encoder_id));
        const Crtc crtc(e ? drmModeGetCrtc(fd, e->crtc_id) : nullptr);

        if (!crtc || !crtc->mode_valid)
        {
            return;
        }

        for (const Monitor& m : m_monitors)
        {
            if (m.card == card && m.crtc == crtc->crtc_id)
            {
                return; // two monitors with one picture
            }
        }

        const char* kind = drmModeGetConnectorTypeName(c->connector_type);
        m_monitors.push_back(
        {
            card, crtc->crtc_id, std::string(kind ? kind : "Display") + "-" + std::to_string(c->connector_type_id),
            crtc->mode.hdisplay, crtc->mode.vdisplay
        });
    }

    static void planes(int fd, std::uint32_t crtc, std::optional<Shown>* primary, std::optional<Shown>* cursor)
    {
        const Planes all(drmModeGetPlaneResources(fd));
        for (std::uint32_t i = 0; all && i < all->count_planes; ++i)
        {
            const Plane p(drmModeGetPlane(fd, all->planes[i]));

            if (!p || p->crtc_id != crtc || !p->fb_id)
            {
                continue;
            }

            const auto v = values(fd, p->plane_id);
            const auto of = [&v](const char* name, std::uint64_t other)
            {
                for (const auto& [n, value] : v)
                {
                    if (n == name)
                    {
                        return value;
                    }
                }

                return other;
            };

            Shown s
            {
                p->fb_id,
                int(std::int32_t(of("CRTC_X", 0))),
                int(std::int32_t(of("CRTC_Y", 0))),
                {
                    int(of("SRC_X", 0) >> 16), int(of("SRC_Y", 0) >> 16), int(of("SRC_W", 0) >> 16),
                    int(of("SRC_H", 0) >> 16)
                }
            };

            const auto type = of("type", DRM_PLANE_TYPE_OVERLAY);

            if (type == DRM_PLANE_TYPE_PRIMARY)
            {
                *primary = s;
            }

            if (type == DRM_PLANE_TYPE_CURSOR)
            {
                *cursor = s;
            }
        }

        if (*primary)
        {
            return;
        }

        const Crtc c(drmModeGetCrtc(fd, crtc)); // a driver without planes
        if (c && c->buffer_id)
        {
            *primary = Shown
            {
                c->buffer_id,
                0,
                0,
                { int(c->x), int(c->y), int(c->width), int(c->height) }
            };
        }
    }

    static std::vector<std::pair<std::string, std::uint64_t>> values(int fd, std::uint32_t plane)
    {
        std::vector<std::pair<std::string, std::uint64_t>> out;

        const Properties all(drmModeObjectGetProperties(fd, plane, DRM_MODE_OBJECT_PLANE));
        for (std::uint32_t i = 0; all && i < all->count_props; ++i)
        {
            if (const Property p(drmModeGetProperty(fd, all->props[i])); p)
            {
                out.emplace_back(p->name, all->prop_values[i]);
            }
        }

        return out;
    }

    // A buffer's pixels as blue, green, red, alpha. One laid out in rows is read as it is; how a card lays out others, only its driver knows.
    std::shared_ptr<Picture> pixels(int fd, std::uint32_t id, std::string* why)
    {
        const Buffer b(drmModeGetFB2(fd, id));

        if (!b || !b->handles[0])
        {
            *why = "the screen's picture is not given to this program";
            return nullptr;
        }

        struct Handles
        { // each look makes new ones
            int fd;
            const drmModeFB2& b;

            ~Handles()
            {
                for (int i = 0; i < 4; ++i)
                {
                    bool seen = b.handles[i] == 0;

                    for (int k = 0; k < i; ++k)
                    {
                        seen = seen || b.handles[k] == b.handles[i];
                    }

                    if (!seen)
                    {
                        drmCloseBufferHandle(fd, b.handles[i]);
                    }
                }
            }
        } const handles{ fd, *b };

        const std::uint64_t modifier = b->flags & DRM_MODE_FB_MODIFIERS ? b->modifier : DRM_FORMAT_MOD_INVALID;

        if (modifier == DRM_FORMAT_MOD_LINEAR || modifier == DRM_FORMAT_MOD_INVALID)
        {
            if (auto p = rows(fd, *b, why))
            {
                return p;
            }
        }

        GlImport::Source s
        {
            int(b->width),
            int(b->height),
            b->pixel_format,
            modifier,
            {}
        };

        std::vector<std::unique_ptr<Fd>> open;
        for (int i = 0; i < 4 && b->handles[i]; ++i)
        {
            auto f = std::make_unique<Fd>();

            if (drmPrimeHandleToFD(fd, b->handles[i], O_RDONLY | O_CLOEXEC, &f->fd) != 0)
            {
                *why = "the screen's picture could not be passed on";
                return nullptr;
            }

            s.planes.push_back({ f->fd, b->offsets[i], b->pitches[i] });
            open.push_back(std::move(f));
        }

        if (!m_gl)
        {
            m_gl = GlImport::make(why);
        }

        return m_gl ? m_gl->read(s, why) : nullptr;
    }

    static std::shared_ptr<Picture> rows(int card, const drmModeFB2& b, std::string* why)
    {
        const auto order = orderOf(b.pixel_format);

        if (!order)
        {
            *why = "unsupported: the screen's colours are in a form this program does not know";
            return nullptr;
        }

        Fd f;

        if (drmPrimeHandleToFD(card, b.handles[0], O_RDONLY | O_CLOEXEC, &f.fd) != 0)
        {
            *why = "the screen's picture could not be passed on";
            return nullptr;
        }

        const std::size_t size = std::size_t(b.offsets[0]) + std::size_t(b.pitches[0]) * b.height;
        void* at = ::mmap(nullptr, size, PROT_READ, MAP_SHARED, f.fd, 0);

        if (at == MAP_FAILED)
        {
            *why = "the screen's picture could not be read";
            return nullptr;
        }

        dma_buf_sync sync{ DMA_BUF_SYNC_START | DMA_BUF_SYNC_READ };
        ::ioctl(f.fd, DMA_BUF_IOCTL_SYNC, &sync);
        auto out = std::make_shared<Picture>(int(b.width), int(b.height));

        const auto* from = static_cast<const std::uint8_t*>(at) + b.offsets[0];
        for (std::uint32_t y = 0; y < b.height; ++y)
        {
            std::uint8_t* to = out->data() + std::ptrdiff_t(y) * out->stride();
            std::memcpy(to, from + std::size_t(y) * b.pitches[0], std::size_t(b.width) * 4);

            if (order->swapped)
            {
                for (std::uint32_t x = 0; x < b.width; ++x)
                {
                    std::swap(to[x * 4], to[x * 4 + 2]);
                }
            }

            if (order->opaque)
            {
                for (std::uint32_t x = 0; x < b.width; ++x)
                {
                    to[x * 4 + 3] = 255;
                }
            }
        }

        sync.flags = DMA_BUF_SYNC_END | DMA_BUF_SYNC_READ;
        ::ioctl(f.fd, DMA_BUF_IOCTL_SYNC, &sync);
        ::munmap(at, size);
        return out;
    }

    struct Order
    {
        bool swapped, opaque;
    };

    static std::optional<Order> orderOf(std::uint32_t format)
    {
        switch (format)
        {
        case DRM_FORMAT_XRGB8888:
            return Order
            {
                false,
                true
            };
        case DRM_FORMAT_ARGB8888:
            return Order
            {
                false,
                false
            };
        case DRM_FORMAT_XBGR8888:
            return Order
            {
                true,
                true
            };
        case DRM_FORMAT_ABGR8888:
            return Order
            {
                true,
                false
            };
        default:
            return std::nullopt;
        }
    }

    // Puts what a plane shows where it shows it. `blend`: over what is there, its colours already multiplied, as cards take pointers.
    static void lay(const Picture& from, const Shown& s, Picture* to, bool blend)
    {
        const int w = s.part.width > 0 ? std::min(s.part.width, from.width() - s.part.x) : from.width();
        const int h = s.part.height > 0 ? std::min(s.part.height, from.height() - s.part.y) : from.height();
        const int left = std::max(0, -s.x), right = std::min(w, to->width() - s.x);
        for (int y = std::max(0, -s.y); y < std::min(h, to->height() - s.y) && right > left; ++y)
        {
            const std::uint8_t* a =
                from.pixels() + std::ptrdiff_t(s.part.y + y) * from.stride() + (s.part.x + left) * 4;
            std::uint8_t* b = to->data() + std::ptrdiff_t(s.y + y) * to->stride() + (s.x + left) * 4;

            if (!blend)
            {
                std::memcpy(b, a, std::size_t(right - left) * 4);
                continue;
            }

            for (int i = 0; i < (right - left) * 4; i += 4)
            {
                for (int c = 0; c < 3; ++c)
                {
                    b[i + c] = std::uint8_t(std::min(255, a[i + c] + b[i + c] * (255 - a[i + 3]) / 255));
                }
            }
        }
    }

    std::vector<int> m_cards;
    std::vector<Monitor> m_monitors;
    std::unique_ptr<GlImport> m_gl; // made by the thread that needs it first, and used by that one only
};

KmsScreen::KmsScreen()
    : d(std::make_unique<Impl>())
{}

KmsScreen::~KmsScreen() = default;

std::unique_ptr<KmsScreen> KmsScreen::open(std::string* why)
{
    std::unique_ptr<KmsScreen> s(new KmsScreen);
    return s->d->open(why) ? std::move(s) : nullptr;
}

std::vector<Display> KmsScreen::displays()
{
    std::vector<Display> out;

    for (const Monitor& m : d->monitors())
    {
        out.push_back({ m.name, m.width, m.height, out.empty() });
    }

    return out;
}

std::shared_ptr<Picture> KmsScreen::grab(int display, std::string* why, Pointer* apart)
{
    return d->grab(display, why, apart);
}

} // namespace updraft::desk
