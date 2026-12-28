#include "KmsScreen.h"

#include "Drop.h"
#include "GlImport.h"
#include "KmsScreenFd.h"
#include "KmsScreenMonitor.h"
#include "Shown.h"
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
using Resources = std::unique_ptr<drmModeRes, Drop<drmModeRes, drmModeFreeResources>>;
using Crtc = std::unique_ptr<drmModeCrtc, Drop<drmModeCrtc, drmModeFreeCrtc>>;
using Connector = std::unique_ptr<drmModeConnector, Drop<drmModeConnector, drmModeFreeConnector>>;
using Encoder = std::unique_ptr<drmModeEncoder, Drop<drmModeEncoder, drmModeFreeEncoder>>;
using Planes = std::unique_ptr<drmModePlaneRes, Drop<drmModePlaneRes, drmModeFreePlaneResources>>;
using Plane = std::unique_ptr<drmModePlane, Drop<drmModePlane, drmModeFreePlane>>;
using Properties = std::unique_ptr<drmModeObjectProperties, Drop<drmModeObjectProperties, drmModeFreeObjectProperties>>;
using Property = std::unique_ptr<drmModePropertyRes, Drop<drmModePropertyRes, drmModeFreeProperty>>;
using Buffer = std::unique_ptr<drmModeFB2, Drop<drmModeFB2, drmModeFreeFB2>>;

}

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

    const std::vector<KmsScreenMonitor>& monitors()
    {
        m_monitors.clear();

        for (std::size_t c = 0; c < m_cards.size(); ++c)
        {
            const Resources resources(drmModeGetResources(m_cards[c]));
            for (int i = 0; resources && i < resources->count_connectors; ++i)
            {
                add(int(c), resources->connectors[i]);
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

        const KmsScreenMonitor monitor = m_monitors[std::size_t(display)];
        const int fd = m_cards[std::size_t(monitor.card)];
        std::optional<Shown> primary;
        std::optional<Shown> cursor;

        planes(fd, monitor.crtc, &primary, &cursor);

        if (!primary)
        {
            return nullptr;
        }

        auto out = std::make_shared<Picture>(monitor.width, monitor.height);

        std::memset(out->data(), 0, std::size_t(out->stride()) * std::size_t(out->height()));

        const auto base = pixels(fd, primary->buffer, why);

        if (!base)
        {
            return nullptr;
        }

        lay(*base, *primary, out.get(), false);

        std::string ignored; // a pointer that can't be read is no reason to show nothing
        const auto currentPixels = cursor ? pixels(fd, cursor->buffer, &ignored) : nullptr;
        if (apart)
        {
            *apart = { currentPixels, cursor ? cursor->x : 0, cursor ? cursor->y : 0 };
        }
        else if (currentPixels)
        {
            lay(*currentPixels, *cursor, out.get(), true);
        }

        return out;
    }

private:
    void add(int card, std::uint32_t id)
    {
        const int fd = m_cards[std::size_t(card)];
        const Connector connector(drmModeGetConnectorCurrent(fd, id));

        if (!connector || connector->connection != DRM_MODE_CONNECTED || !connector->encoder_id)
        {
            return;
        }

        const Encoder encoder(drmModeGetEncoder(fd, connector->encoder_id));
        const Crtc crtc(encoder ? drmModeGetCrtc(fd, encoder->crtc_id) : nullptr);

        if (!crtc || !crtc->mode_valid)
        {
            return;
        }

        for (const KmsScreenMonitor& m : m_monitors)
        {
            if (m.card == card && m.crtc == crtc->crtc_id)
            {
                return; // two monitors with one picture
            }
        }

        const char* kind = drmModeGetConnectorTypeName(connector->connector_type);

        m_monitors.push_back(
            {
                card, crtc->crtc_id,
                std::string(kind ? kind : "Display") + "-" + std::to_string(connector->connector_type_id),
                crtc->mode.hdisplay, crtc->mode.vdisplay
            });
    }

    static void planes(int fd, std::uint32_t crtc, std::optional<Shown>* primary, std::optional<Shown>* cursor)
    {
        const Planes all(drmModeGetPlaneResources(fd));
        for (std::uint32_t i = 0; all && i < all->count_planes; ++i)
        {
            const Plane plane(drmModeGetPlane(fd, all->planes[i]));

            if (!plane || plane->crtc_id != crtc || !plane->fb_id)
            {
                continue;
            }

            const auto currentValues = values(fd, plane->plane_id);

            const auto of = [&currentValues](const char* name, std::uint64_t other)
            {
                for (const auto& [n, value] : currentValues)
                {
                    if (n == name)
                    {
                        return value;
                    }
                }

                return other;
            };

            Shown shown
            {
                plane->fb_id,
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
                *primary = shown;
            }

            if (type == DRM_PLANE_TYPE_CURSOR)
            {
                *cursor = shown;
            }
        }

        if (*primary)
        {
            return;
        }

        const Crtc currentCrtc(drmModeGetCrtc(fd, crtc)); // a driver without planes
        if (currentCrtc && currentCrtc->buffer_id)
        {
            *primary = Shown
            {
                currentCrtc->buffer_id,
                0,
                0,
                {
                    int(currentCrtc->x), int(currentCrtc->y), int(currentCrtc->width), int(currentCrtc->height)
                }
            };
        }
    }

    static std::vector<std::pair<std::string, std::uint64_t>> values(int fd, std::uint32_t plane)
    {
        std::vector<std::pair<std::string, std::uint64_t>> out;

        const Properties all(drmModeObjectGetProperties(fd, plane, DRM_MODE_OBJECT_PLANE));
        for (std::uint32_t i = 0; all && i < all->count_props; ++i)
        {
            if (const Property property(drmModeGetProperty(fd, all->props[i])); property)
            {
                out.emplace_back(property->name, all->prop_values[i]);
            }
        }

        return out;
    }

    // A buffer's pixels as blue, green, red, alpha. One laid out in rows is read as it is; how a card lays out others,
    // only its driver knows.
    std::shared_ptr<Picture> pixels(int fd, std::uint32_t id, std::string* why)
    {
        const Buffer buffer(drmModeGetFB2(fd, id));

        if (!buffer || !buffer->handles[0])
        {
            *why = "the screen's picture is not given to this program";

            return nullptr;
        }

        // each look makes new ones
        struct Handles
        {
            int fd;
            const drmModeFB2& buffer;

            ~Handles()
            {
                for (int i = 0; i < 4; ++i)
                {
                    bool seen = buffer.handles[i] == 0;

                    for (int k = 0; k < i; ++k)
                    {
                        seen = seen || buffer.handles[k] == buffer.handles[i];
                    }

                    if (!seen)
                    {
                        drmCloseBufferHandle(fd, buffer.handles[i]);
                    }
                }
            }
        } const handles{ fd, *buffer };

        const std::uint64_t modifier =
            buffer->flags & DRM_MODE_FB_MODIFIERS ? buffer->modifier : DRM_FORMAT_MOD_INVALID;

        if (modifier == DRM_FORMAT_MOD_LINEAR || modifier == DRM_FORMAT_MOD_INVALID)
        {
            if (auto currentRows = rows(fd, *buffer, why))
            {
                return currentRows;
            }
        }

        GlImport::Source source
        {
            int(buffer->width),
            int(buffer->height),
            buffer->pixel_format,
            modifier,
            {}
        };

        std::vector<std::unique_ptr<KmsScreenFd>> open;
        for (int i = 0; i < 4 && buffer->handles[i]; ++i)
        {
            auto f = std::make_unique<KmsScreenFd>();

            if (drmPrimeHandleToFD(fd, buffer->handles[i], O_RDONLY | O_CLOEXEC, &f->fd) != 0)
            {
                *why = "the screen's picture could not be passed on";

                return nullptr;
            }

            source.planes.push_back({ f->fd, buffer->offsets[i], buffer->pitches[i] });
            open.push_back(std::move(f));
        }

        if (!m_gl)
        {
            m_gl = GlImport::make(why);
        }

        return m_gl ? m_gl->read(source, why) : nullptr;
    }

    static std::shared_ptr<Picture> rows(int card, const drmModeFB2& b, std::string* why)
    {
        const auto order = orderOf(b.pixel_format);

        if (!order)
        {
            *why = "unsupported: the screen's colours are in a form this program does not know";

            return nullptr;
        }

        KmsScreenFd f;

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
            putInOrder(to, b.width, *order);
        }

        sync.flags = DMA_BUF_SYNC_END | DMA_BUF_SYNC_READ;
        ::ioctl(f.fd, DMA_BUF_IOCTL_SYNC, &sync);
        ::munmap(at, size);
        return out;
    }

    struct Order
    {
        bool swapped;
        bool opaque;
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

    // A row as blue, green, red, alpha.
    static void putInOrder(std::uint8_t* row, std::uint32_t width, const Order& order)
    {
        for (std::uint32_t x = 0; order.swapped && x < width; ++x)
        {
            std::swap(row[x * 4], row[x * 4 + 2]);
        }

        for (std::uint32_t x = 0; order.opaque && x < width; ++x)
        {
            row[x * 4 + 3] = 255;
        }
    }

    // Puts what a plane shows where it shows it. `blend`: over what is there, its colours already multiplied, as cards
    // take pointers.
    static void lay(const Picture& from, const Shown& s, Picture* to, bool blend)
    {
        const int w = s.part.width > 0 ? std::min(s.part.width, from.width() - s.part.x) : from.width();
        const int h = s.part.height > 0 ? std::min(s.part.height, from.height() - s.part.y) : from.height();
        const int left = std::max(0, -s.x);
        const int right = std::min(w, to->width() - s.x);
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

            blendRow(a, b, (right - left) * 4);
        }
    }

    static void blendRow(const std::uint8_t* from, std::uint8_t* to, int bytes)
    {
        for (int i = 0; i < bytes; i += 4)
        {
            for (int c = 0; c < 3; ++c)
            {
                to[i + c] = std::uint8_t(std::min(255, from[i + c] + to[i + c] * (255 - from[i + 3]) / 255));
            }
        }
    }

    std::vector<int> m_cards;
    std::vector<KmsScreenMonitor> m_monitors;
    std::unique_ptr<GlImport> m_gl; // made by the thread that needs it first, and used by that one only
};

KmsScreen::KmsScreen()
    : d(std::make_unique<Impl>())
{}

KmsScreen::~KmsScreen() = default;

std::unique_ptr<KmsScreen> KmsScreen::open(std::string* why)
{
    std::unique_ptr<KmsScreen> screen(new KmsScreen);

    return screen->d->open(why) ? std::move(screen) : nullptr;
}

std::vector<Display> KmsScreen::displays()
{
    std::vector<Display> out;

    for (const KmsScreenMonitor& m : d->monitors())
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
