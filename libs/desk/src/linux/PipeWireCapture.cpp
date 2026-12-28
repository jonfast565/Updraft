#include "PipeWireCapture.h"

#include <pipewire/pipewire.h>
#include <spa/buffer/meta.h>
#include <spa/param/buffers.h>
#include <spa/param/video/format-utils.h>
#include <spa/pod/builder.h>

#include <chrono>
#include <condition_variable>
#include <cstring>
#include <mutex>
#include "updraft/desk/Picture.h"

namespace updraft::desk
{

struct PipeWireCapture::Impl
{
    Desktop::FrameSink sink;
    std::function<void()> lost;
    pw_thread_loop* loop = nullptr;
    pw_context* context = nullptr;
    pw_core* core = nullptr;
    pw_stream* stream = nullptr;
    spa_hook hook{};
    pw_registry* registry = nullptr;
    spa_hook registryHook{};
    std::uint32_t node = 0;
    spa_video_info_raw format{};
    std::vector<Rect> dirty; // of frames passed over for a newer one
    bool everything = true;  // a frame came without saying what changed

    mutable std::mutex lock;
    std::condition_variable changed;
    int width = 0;
    int height = 0;
    bool failed = false;
    bool stopping = false;

    static void onState(void* self, pw_stream_state, pw_stream_state now, const char*)
    {
        auto* impl = static_cast<Impl*>(self);
        if (now == PW_STREAM_STATE_ERROR || now == PW_STREAM_STATE_UNCONNECTED)
        {
            impl->gone();
        }
    }

    // When the desktop or its portal's own part dies, the stream only pauses, as it also does at other times. Its node
    // goes.
    static void onRemoved(void* self, std::uint32_t id)
    {
        auto* impl = static_cast<Impl*>(self);
        if (id == impl->node)
        {
            impl->gone();
        }
    }

    void gone()
    {
        {
            const std::lock_guard guard(lock);

            if (stopping || std::exchange(failed, true))
            {
                return;
            }
        }

        changed.notify_all();

        if (lost)
        {
            lost();
        }
    }

    // The compositor chose a format: agree on plain memory, and ask for damage and crop.
    static void onParam(void* self, std::uint32_t id, const spa_pod* param)
    {
        auto* impl = static_cast<Impl*>(self);
        std::uint32_t type = 0;
        std::uint32_t subtype = 0;

        if (!param || id != SPA_PARAM_Format || spa_format_parse(param, &type, &subtype) < 0)
        {
            return;
        }

        if (type != SPA_MEDIA_TYPE_video || subtype != SPA_MEDIA_SUBTYPE_raw ||
            spa_format_video_raw_parse(param, &impl->format) < 0)
        {
            return;
        }

        std::uint8_t space[1024];
        spa_pod_builder b;

        spa_pod_builder_init(&b, space, sizeof space);

        constexpr int kRegion = int(sizeof(spa_meta_region));
        const spa_pod* params[] =
        {
            static_cast<const spa_pod*>(spa_pod_builder_add_object(
                &b, SPA_TYPE_OBJECT_ParamBuffers, SPA_PARAM_Buffers, SPA_PARAM_BUFFERS_dataType,
                SPA_POD_CHOICE_FLAGS_Int((1 << SPA_DATA_MemPtr) | (1 << SPA_DATA_MemFd)))),
            static_cast<const spa_pod*>(spa_pod_builder_add_object(
                &b, SPA_TYPE_OBJECT_ParamMeta, SPA_PARAM_Meta, SPA_PARAM_META_type, SPA_POD_Id(SPA_META_VideoDamage),
                SPA_PARAM_META_size, SPA_POD_CHOICE_RANGE_Int(kRegion * 16, kRegion, kRegion * 16))),
            static_cast<const spa_pod*>(spa_pod_builder_add_object(&b, SPA_TYPE_OBJECT_ParamMeta, SPA_PARAM_Meta,
                                                                   SPA_PARAM_META_type, SPA_POD_Id(SPA_META_VideoCrop),
                                                                   SPA_PARAM_META_size, SPA_POD_Int(kRegion))),
        };

        pw_stream_update_params(impl->stream, params, 3);

        {
            const std::lock_guard guard(impl->lock);

            impl->width = int(impl->format.size.width);
            impl->height = int(impl->format.size.height);
            impl->everything = true;
        }

        impl->changed.notify_all();
    }

    static void onProcess(void* self)
    {
        auto* impl = static_cast<Impl*>(self);
        pw_buffer* newest = nullptr;

        while (pw_buffer* b = pw_stream_dequeue_buffer(impl->stream))
        {
            if (newest)
            {
                pw_stream_queue_buffer(impl->stream, newest);
            }

            newest = b;
            impl->noteDamage(b->buffer);
        }

        if (!newest)
        {
            return;
        }

        impl->deliver(newest->buffer);
        pw_stream_queue_buffer(impl->stream, newest);
    }

    void noteDamage(spa_buffer* b)
    {
        const spa_meta* meta = spa_buffer_find_meta(b, SPA_META_VideoDamage);

        if (!meta)
        {
            everything = true;
            return;
        }

        const auto* r = static_cast<const spa_meta_region*>(meta->data);
        for (std::size_t i = 0; i < meta->size / sizeof *r && r[i].region.size.width > 0 && r[i].region.size.height > 0;
             ++i)
        {
            dirty.push_back(
            {
                r[i].region.position.x, r[i].region.position.y, int(r[i].region.size.width),
                int(r[i].region.size.height)
            });
        }
    }

    void deliver(spa_buffer* b)
    {
        const spa_data& data = b->datas[0];
        const spa_chunk* chunk = data.chunk;

        if (!data.data || !chunk || chunk->size == 0 || (chunk->flags & SPA_CHUNK_FLAG_CORRUPTED))
        {
            return; // e.g. only the pointer's data
        }

        const int w = int(format.size.width);
        const int h = int(format.size.height);
        const int stride = chunk->stride > 0 ? chunk->stride : w * 4;

        if (stride < w * 4 || std::size_t(chunk->offset) + std::size_t(stride) * std::size_t(h) > data.maxsize)
        {
            return;
        }

        const auto* from = static_cast<const std::uint8_t*>(data.data) + chunk->offset;
        const bool redFirst = format.format == SPA_VIDEO_FORMAT_RGBx || format.format == SPA_VIDEO_FORMAT_RGBA;
        auto picture = std::make_shared<Picture>(w, h);

        for (int y = 0; y < h; ++y)
        {
            std::uint8_t* to = picture->data() + std::ptrdiff_t(y) * picture->stride();

            std::memcpy(to, from + std::ptrdiff_t(y) * stride, std::size_t(w) * 4);

            for (int x = 0; redFirst && x < w; ++x)
            {
                std::swap(to[x * 4], to[x * 4 + 2]);
            }
        }

        Frame frame;
        frame.image = std::move(picture);
        frame.captured = Clock::now();

        if (!everything && !dirty.empty())
        {
            frame.dirty = dirty;
        }

        dirty.clear();
        everything = false;
        sink(std::move(frame));
    }

    bool offerFormats()
    {
        std::uint8_t space[1024];
        spa_pod_builder b;

        spa_pod_builder_init(&b, space, sizeof space);

        const spa_rectangle size{ 1920, 1080 };
        const spa_rectangle smallest{ 1, 1 };
        const spa_rectangle largest{ 16384, 16384 };
        const spa_fraction rate{ 60, 1 };
        const spa_fraction slowest{ 0, 1 };
        const spa_fraction fastest{ 60, 1 };
        const auto* format = static_cast<const spa_pod*>(spa_pod_builder_add_object(
            &b, SPA_TYPE_OBJECT_Format, SPA_PARAM_EnumFormat, SPA_FORMAT_mediaType, SPA_POD_Id(SPA_MEDIA_TYPE_video),
            SPA_FORMAT_mediaSubtype, SPA_POD_Id(SPA_MEDIA_SUBTYPE_raw), SPA_FORMAT_VIDEO_format,
            SPA_POD_CHOICE_ENUM_Id(5, SPA_VIDEO_FORMAT_BGRx, SPA_VIDEO_FORMAT_BGRx, SPA_VIDEO_FORMAT_BGRA,
                                   SPA_VIDEO_FORMAT_RGBx, SPA_VIDEO_FORMAT_RGBA),
            SPA_FORMAT_VIDEO_size, SPA_POD_CHOICE_RANGE_Rectangle(&size, &smallest, &largest),
            SPA_FORMAT_VIDEO_framerate, SPA_POD_CHOICE_RANGE_Fraction(&rate, &slowest, &fastest)));

        return pw_stream_connect(stream, PW_DIRECTION_INPUT, node,
                                 pw_stream_flags(PW_STREAM_FLAG_AUTOCONNECT | PW_STREAM_FLAG_MAP_BUFFERS |
                                                 PW_STREAM_FLAG_DONT_RECONNECT),
                                 &format, 1) >= 0;
    }

    bool connect(int fd, std::uint32_t screen)
    {
        node = screen;

        static const pw_stream_events events = []
        {
            pw_stream_events e{};
            e.version = PW_VERSION_STREAM_EVENTS;
            e.state_changed = &onState;
            e.param_changed = &onParam;
            e.process = &onProcess;

            return e;
        }();

        core = pw_context_connect_fd(context, fd, nullptr, 0); // owns the descriptor from here on

        if (!core)
        {
            return false;
        }

        static const pw_registry_events registryEvents = []
        {
            pw_registry_events e{};
            e.version = PW_VERSION_REGISTRY_EVENTS;
            e.global_remove = &onRemoved;

            return e;
        }();

        registry = pw_core_get_registry(core, PW_VERSION_REGISTRY, 0);

        if (!registry)
        {
            return false;
        }

        pw_registry_add_listener(registry, &registryHook, &registryEvents, this);
        stream = pw_stream_new(core, "Updraft screen",
                               pw_properties_new(PW_KEY_MEDIA_TYPE, "Video", PW_KEY_MEDIA_CATEGORY, "Capture",
                                                 PW_KEY_MEDIA_ROLE, "Screen", nullptr));

        if (!stream)
        {
            return false;
        }

        pw_stream_add_listener(stream, &hook, &events, this);
        return offerFormats();
    }
};

PipeWireCapture::PipeWireCapture(Desktop::FrameSink sink, std::function<void()> lost)
    : d(std::make_unique<Impl>())
{
    static const bool once = []
    {
        pw_init(nullptr, nullptr);
        return true;
    }();

    (void)once;
    d->sink = std::move(sink);
    d->lost = std::move(lost);
}

PipeWireCapture::~PipeWireCapture()
{
    {
        const std::lock_guard guard(d->lock);

        d->stopping = true;
    }

    if (d->loop)
    {
        pw_thread_loop_stop(d->loop); // no callback runs after this
    }

    if (d->stream)
    {
        pw_stream_destroy(d->stream);
    }

    if (d->registry)
    {
        pw_proxy_destroy(reinterpret_cast<pw_proxy*>(d->registry));
    }

    if (d->core)
    {
        pw_core_disconnect(d->core);
    }

    if (d->context)
    {
        pw_context_destroy(d->context);
    }

    if (d->loop)
    {
        pw_thread_loop_destroy(d->loop);
    }
}

bool PipeWireCapture::start(Fd remote, std::uint32_t node, std::string* err)
{
    d->loop = pw_thread_loop_new("updraft-desk", nullptr);
    d->context = d->loop ? pw_context_new(pw_thread_loop_get_loop(d->loop), nullptr, 0) : nullptr;

    if (!d->context || pw_thread_loop_start(d->loop) < 0)
    {
        *err = "PipeWire does not start";

        return false;
    }

    pw_thread_loop_lock(d->loop);

    const bool ok = d->connect(remote.release(), node);

    pw_thread_loop_unlock(d->loop);

    if (!ok)
    {
        *err = "PipeWire refused the screen's video";

        return false;
    }

    std::unique_lock guard(d->lock);

    const auto isKnown = [this]
    {
        return d->width > 0 || d->failed;
    };

    const bool known = d->changed.wait_for(guard, std::chrono::seconds(10), isKnown);

    if (known && !d->failed)
    {
        return true;
    }

    // no format this build reads, or no session manager (WirePlumber) that connects the two
    *err = known ? "the desktop ended the screen's video" : "the desktop sent no video this build can read";

    return false;
}

int PipeWireCapture::width() const
{
    const std::lock_guard guard(d->lock);

    return d->width;
}

int PipeWireCapture::height() const
{
    const std::lock_guard guard(d->lock);

    return d->height;
}

} // namespace updraft::desk
