#include "VaEncoder.h"

#include "../H264Headers.h"
#include "updraft/desk/Pixels.h"

#include <va/va.h>
#include <va/va_drm.h>
#include <va/va_enc_h264.h>

#include <algorithm>
#include <array>
#include <cstring>
#include <dlfcn.h>
#include <fcntl.h>
#include <unistd.h>
#include <vector>

namespace updraft::desk
{

namespace
{

// The parts of libva that are used, from the library this computer has.
struct Va
{
#define UPDRAFT_VA(F) \
    F(vaInitialize) F(vaTerminate) F(vaSetErrorCallback) F(vaSetInfoCallback) F(vaMaxNumEntrypoints) F(vaQueryConfigEntrypoints) F(vaGetConfigAttributes) \
    F(vaCreateConfig) F(vaDestroyConfig) F(vaCreateSurfaces) F(vaDestroySurfaces) F(vaCreateContext) F(vaDestroyContext) F(vaCreateBuffer) \
    F(vaDestroyBuffer) F(vaMapBuffer) F(vaUnmapBuffer) F(vaCreateImage) F(vaDestroyImage) F(vaPutImage) F(vaBeginPicture) F(vaRenderPicture) \
    F(vaEndPicture) F(vaSyncSurface)
#define UPDRAFT_VA_FIELD(name) decltype(&::name) name = nullptr;
    UPDRAFT_VA(UPDRAFT_VA_FIELD)
    decltype(&::vaGetDisplayDRM) vaGetDisplayDRM = nullptr;

    static const Va* get() // null: not here
    {
        static const Va va;
        return va.m_all ? &va : nullptr;
    }

private:
    Va()
    {
        void *lib = ::dlopen("libva.so.2", RTLD_NOW), *drm = ::dlopen("libva-drm.so.2", RTLD_NOW); // stay loaded

        if (!lib || !drm)
        {
            return;
        }

        m_all = true;
#define UPDRAFT_VA_LOAD(name) m_all = load(lib, #name, &name) && m_all;
        UPDRAFT_VA(UPDRAFT_VA_LOAD)
        m_all = load(drm, "vaGetDisplayDRM", &vaGetDisplayDRM) && m_all;
    }

    template <class F>
    static bool load(void* lib, const char* name, F* to)
    {
        *to = reinterpret_cast<F>(::dlsym(lib, name));
        return *to != nullptr;
    }

    bool m_all = false;
};

// A graphics card that encodes H.264.
class Card
{
public:
    static std::unique_ptr<Card> open()
    {
        const Va* va = Va::get();
        for (int i = 128; va && i < 136; ++i)
        {
            const int fd = ::open(("/dev/dri/renderD" + std::to_string(i)).c_str(), O_RDWR | O_CLOEXEC);

            if (fd < 0)
            {
                continue;
            }

            std::unique_ptr<Card> c(new Card(*va, fd));
            if (c->begin())
            {
                return c;
            }
        }

        return nullptr;
    }

    ~Card()
    {
        if (m_config != VA_INVALID_ID)
        {
            va.vaDestroyConfig(d, m_config);
        }

        if (d)
        {
            va.vaTerminate(d);
        }

        ::close(m_fd);
    }

    VAConfigID config() const { return m_config; }

    bool holdsRate() const { return m_rate != VA_RC_CQP; }

    bool takes(unsigned header) const { return (m_headers & header) != 0; }

    const Va& va;
    VADisplay d = nullptr;

private:
    Card(const Va& v, int fd)
        : va(v),
          m_fd(fd)
    {}

    bool begin()
    {
        d = va.vaGetDisplayDRM(m_fd);

        if (!d)
        {
            return false;
        }

        va.vaSetErrorCallback(d, nullptr, nullptr);
        va.vaSetInfoCallback(d, nullptr, nullptr);

        int major = 0, minor = 0;
        if (va.vaInitialize(d, &major, &minor) != VA_STATUS_SUCCESS)
        {
            return false;
        }

        std::vector<VAEntrypoint> can(std::size_t(std::max(1, va.vaMaxNumEntrypoints(d))));
        int count = 0;

        if (va.vaQueryConfigEntrypoints(d, VAProfileH264ConstrainedBaseline, can.data(), &count) != VA_STATUS_SUCCESS)
        {
            return false;
        }

        can.resize(std::size_t(count));

        for (const VAEntrypoint e : { VAEntrypointEncSlice, VAEntrypointEncSliceLP })
        {
            if (std::find(can.begin(), can.end(), e) != can.end() && configure(e))
            {
                return true;
            }
        }

        return false;
    }

    bool configure(VAEntrypoint e)
    {
        std::array<VAConfigAttrib, 3> a
        {
            { { VAConfigAttribRTFormat, 0 }, { VAConfigAttribRateControl, 0 }, { VAConfigAttribEncPackedHeaders, 0 } }
        };

        if (va.vaGetConfigAttributes(d, VAProfileH264ConstrainedBaseline, e, a.data(), int(a.size())) !=
            VA_STATUS_SUCCESS)
        {
            return false;
        }

        const auto known = [](const VAConfigAttrib& x)
        {
            return x.value == VA_ATTRIB_NOT_SUPPORTED ? 0u : x.value;
        };

        if (!(known(a[0]) & VA_RT_FORMAT_YUV420))
        {
            return false;
        }

        m_rate = known(a[1]) & VA_RC_CBR ? VA_RC_CBR : known(a[1]) & VA_RC_VBR ? VA_RC_VBR : VA_RC_CQP;
        m_headers = known(a[2]) & (VA_ENC_PACKED_HEADER_SEQUENCE | VA_ENC_PACKED_HEADER_SLICE);
        a[0].value = VA_RT_FORMAT_YUV420;
        a[1].value = m_rate;
        a[2].value = m_headers;
        return va.vaCreateConfig(d, VAProfileH264ConstrainedBaseline, e, a.data(), m_headers ? 3 : 2, &m_config) ==
               VA_STATUS_SUCCESS;
    }

    int m_fd;
    VAConfigID m_config = VA_INVALID_ID;
    unsigned m_rate = VA_RC_CQP, m_headers = 0;
};

// The buffers that describe one picture to the driver, given back together.
class Buffers
{
public:
    Buffers(const Card& c, VAContextID context)
        : m_card(c),
          m_context(context)
    {}

    ~Buffers()
    {
        for (VABufferID b : m_all)
        {
            m_card.va.vaDestroyBuffer(m_card.d, b);
        }
    }

    Buffers(const Buffers&) = delete;
    Buffers& operator=(const Buffers&) = delete;

    void add(VABufferType type, const void* data, std::size_t size)
    {
        VABufferID id = VA_INVALID_ID;
        m_ok = m_ok && m_card.va.vaCreateBuffer(m_card.d, m_context, type, unsigned(size), 1, const_cast<void*>(data),
                                                &id) == VA_STATUS_SUCCESS;

        if (m_ok)
        {
            m_all.push_back(id);
        }
    }

    template <class T>
    void add(VABufferType type, const T& t)
    {
        add(type, &t, sizeof t);
    }

    template <class T>
    void misc(VAEncMiscParameterType type, const T& t)
    {
        alignas(VAEncMiscParameterBuffer) std::array<unsigned char, sizeof(VAEncMiscParameterBuffer) + sizeof(T)> all{};
        std::memcpy(all.data(), &type, sizeof type);
        std::memcpy(all.data() + offsetof(VAEncMiscParameterBuffer, data), &t, sizeof t);
        add(VAEncMiscParameterBufferType, all.data(), all.size());
    }

    void header(VAEncPackedHeaderType type, const H264Headers::Bits& h)
    {
        VAEncPackedHeaderParameterBuffer p{};
        p.type = type;
        p.bit_length = unsigned(h.count);
        p.has_emulation_bytes = 1;
        add(VAEncPackedHeaderParameterBufferType, p);
        add(VAEncPackedHeaderDataBufferType, h.bytes.data(), h.bytes.size());
    }

    bool render()
    {
        return m_ok &&
               m_card.va.vaRenderPicture(m_card.d, m_context, m_all.data(), int(m_all.size())) == VA_STATUS_SUCCESS;
    }

private:
    const Card& m_card;
    VAContextID m_context;
    std::vector<VABufferID> m_all;
    bool m_ok = true;
};

// The surfaces for pictures of one size.
class Stream
{
public:
    Stream(const Card& c, int w, int h)
        : m_card(c),
          m_headers(w, h, 60),
          m_width(w),
          m_height(h)
    {}

    ~Stream()
    {
        const Va& va = m_card.va;

        if (m_image.image_id != VA_INVALID_ID)
        {
            va.vaDestroyImage(m_card.d, m_image.image_id);
        }

        if (m_coded != VA_INVALID_ID)
        {
            va.vaDestroyBuffer(m_card.d, m_coded);
        }

        if (m_context != VA_INVALID_ID)
        {
            va.vaDestroyContext(m_card.d, m_context);
        }

        if (m_made)
        {
            va.vaDestroySurfaces(m_card.d, m_surfaces.data(), int(m_surfaces.size()));
        }
    }

    bool begin()
    {
        const Va& va = m_card.va;
        const unsigned w = unsigned(m_headers.blocksAcross() * 16), h = unsigned(m_headers.blocksDown() * 16);
        m_made = va.vaCreateSurfaces(m_card.d, VA_RT_FORMAT_YUV420, w, h, m_surfaces.data(),
                                     unsigned(m_surfaces.size()), nullptr, 0) == VA_STATUS_SUCCESS;

        if (!m_made)
        {
            return false;
        }

        if (va.vaCreateContext(m_card.d, m_card.config(), int(w), int(h), VA_PROGRESSIVE, m_surfaces.data(),
                               int(m_surfaces.size()), &m_context) != VA_STATUS_SUCCESS)
        {
            return false;
        }

        VAImageFormat nv12{};
        nv12.fourcc = VA_FOURCC_NV12;
        nv12.byte_order = VA_LSB_FIRST;
        nv12.bits_per_pixel = 12;

        if (va.vaCreateImage(m_card.d, &nv12, int(w), int(h), &m_image) != VA_STATUS_SUCCESS)
        {
            m_image.image_id = VA_INVALID_ID;
            return false;
        }

        if (m_image.num_planes != 2 || m_image.pitches[0] != m_image.pitches[1])
        {
            return false;
        }

        return va.vaCreateBuffer(m_card.d, m_context, VAEncCodedBufferType, w * h * 3 / 2 + 65'536, 1, nullptr,
                                 &m_coded) == VA_STATUS_SUCCESS;
    }

    bool is(int w, int h) const { return w == m_width && h == m_height; }

    bool encode(const Image& picture, bool key, const EncodeSettings& s, std::string* out)
    {
        if (key)
        {
            m_number = 0;
            ++m_keys;
        }

        const VASurfaceID made = m_surfaces[1 + m_turn], before = m_surfaces[2 - m_turn];

        if (!upload(picture) || m_card.va.vaBeginPicture(m_card.d, m_context, m_surfaces[0]) != VA_STATUS_SUCCESS)
        {
            return false;
        }

        Buffers b(m_card, m_context);
        describe(&b, key, s, made, before);

        const bool drawn = b.render();
        if (m_card.va.vaEndPicture(m_card.d, m_context) != VA_STATUS_SUCCESS || !drawn || !take(out))
        {
            return false;
        }

        m_turn = 1 - m_turn;
        ++m_number;
        return true;
    }

    std::string sets() const { return m_headers.sets(); }

private:
    bool upload(const Image& p)
    {
        const Va& va = m_card.va;
        void* bytes = nullptr;

        if (va.vaMapBuffer(m_card.d, m_image.buf, &bytes) != VA_STATUS_SUCCESS)
        {
            return false;
        }

        auto* base = static_cast<std::uint8_t*>(bytes);
        const int stride = int(m_image.pitches[0]);
        Pixels::toNv12(p, base + m_image.offsets[0], base + m_image.offsets[1], stride);
        fill(base + m_image.offsets[0], stride, m_height, m_image.height, 1);
        fill(base + m_image.offsets[1], stride, m_height / 2, m_image.height / 2, 2);
        va.vaUnmapBuffer(m_card.d, m_image.buf);
        return va.vaPutImage(m_card.d, m_surfaces[0], m_image.image_id, 0, 0, m_image.width, m_image.height, 0, 0,
                             m_image.width, m_image.height) == VA_STATUS_SUCCESS;
    }

    // Blocks are whole: what is past the edge goes on like the edge, which costs the least.
    void fill(std::uint8_t* plane, int stride, int rows, int all, int step) const
    {
        for (int y = 0; y < rows; ++y)
        {
            for (int x = m_width; x < m_image.width; ++x)
            {
                plane[y * stride + x] = plane[y * stride + x - step];
            }
        }

        for (int y = rows; y < all; ++y)
        {
            std::memcpy(plane + y * stride, plane + (rows - 1) * stride, std::size_t(m_image.width));
        }
    }

    void describe(Buffers* b, bool key, const EncodeSettings& s, VASurfaceID made, VASurfaceID before) const
    {
        if (key)
        {
            b->add(VAEncSequenceParameterBufferType, sequence(s));
        }

        if (m_card.holdsRate())
        {
            rate(b, s);
        }

        b->add(VAEncPictureParameterBufferType, picture(key, made, before));

        if (key && m_card.takes(VA_ENC_PACKED_HEADER_SEQUENCE))
        {
            const std::string sets = m_headers.sets();
            b->header(VAEncPackedHeaderSequence, { sets, sets.size() * 8 });
        }

        if (m_card.takes(VA_ENC_PACKED_HEADER_SLICE))
        {
            b->header(VAEncPackedHeaderSlice, m_headers.slice(key, m_number, m_keys));
        }

        b->add(VAEncSliceParameterBufferType, slice(key, before));
    }

    VAEncSequenceParameterBufferH264 sequence(const EncodeSettings& s) const
    {
        VAEncSequenceParameterBufferH264 q{};
        q.level_idc = std::uint8_t(m_headers.level());
        q.intra_period = q.intra_idr_period = 1u << 20; // key pictures come when they are asked for
        q.ip_period = 1;
        q.bits_per_second = m_card.holdsRate() ? unsigned(s.bitrate) : 0;
        q.max_num_ref_frames = 1;
        q.picture_width_in_mbs = std::uint16_t(m_headers.blocksAcross());
        q.picture_height_in_mbs = std::uint16_t(m_headers.blocksDown());
        q.seq_fields.bits.chroma_format_idc = 1;
        q.seq_fields.bits.frame_mbs_only_flag = 1;
        q.seq_fields.bits.direct_8x8_inference_flag = 1;
        q.seq_fields.bits.log2_max_frame_num_minus4 = H264Headers::kFrameNumBits - 4;
        q.seq_fields.bits.pic_order_cnt_type = 2;
        const int right = m_headers.blocksAcross() * 16 - m_width, bottom = m_headers.blocksDown() * 16 - m_height;
        q.frame_cropping_flag = right || bottom;
        q.frame_crop_right_offset = unsigned(right / 2);
        q.frame_crop_bottom_offset = unsigned(bottom / 2);
        return q;
    }

    static void rate(Buffers* b, const EncodeSettings& s)
    {
        VAEncMiscParameterRateControl r{};
        r.bits_per_second = unsigned(s.bitrate);
        r.target_percentage = 100;
        r.window_size = 500; // milliseconds
        r.initial_qp = H264Headers::kQp;
        b->misc(VAEncMiscParameterTypeRateControl, r);
        VAEncMiscParameterFrameRate f{};
        f.framerate = unsigned(std::max(1, s.fps));
        b->misc(VAEncMiscParameterTypeFrameRate, f);
        VAEncMiscParameterHRD h{};
        h.buffer_size = unsigned(s.bitrate / 2);
        h.initial_buffer_fullness = h.buffer_size * 3 / 4;
        b->misc(VAEncMiscParameterTypeHRD, h);
    }

    VAPictureH264 shown(VASurfaceID id, std::uint32_t number) const
    {
        VAPictureH264 p{};
        p.picture_id = id;
        p.frame_idx = number % (1u << H264Headers::kFrameNumBits);
        p.flags = id == VA_INVALID_SURFACE ? VA_PICTURE_H264_INVALID : VA_PICTURE_H264_SHORT_TERM_REFERENCE;
        p.TopFieldOrderCnt = p.BottomFieldOrderCnt = id == VA_INVALID_SURFACE ? 0 : int(number * 2);
        return p;
    }

    VAEncPictureParameterBufferH264 picture(bool key, VASurfaceID made, VASurfaceID before) const
    {
        VAEncPictureParameterBufferH264 p{};
        p.CurrPic = shown(made, m_number);
        p.CurrPic.flags = 0;
        std::fill(std::begin(p.ReferenceFrames), std::end(p.ReferenceFrames), shown(VA_INVALID_SURFACE, 0));

        if (!key)
        {
            p.ReferenceFrames[0] = shown(before, m_number - 1);
        }

        p.coded_buf = m_coded;
        p.frame_num = std::uint16_t(p.CurrPic.frame_idx);
        p.pic_init_qp = H264Headers::kQp;
        p.pic_fields.bits.idr_pic_flag = key;
        p.pic_fields.bits.reference_pic_flag = 1;
        p.pic_fields.bits.deblocking_filter_control_present_flag = 1;
        return p;
    }

    VAEncSliceParameterBufferH264 slice(bool key, VASurfaceID before) const
    {
        VAEncSliceParameterBufferH264 s{};
        s.num_macroblocks = unsigned(m_headers.blocksAcross() * m_headers.blocksDown());
        s.macroblock_info = VA_INVALID_ID;
        s.slice_type = key ? 7 : 5;
        s.idr_pic_id = std::uint16_t(m_keys & 1);
        std::fill(std::begin(s.RefPicList0), std::end(s.RefPicList0), shown(VA_INVALID_SURFACE, 0));
        std::fill(std::begin(s.RefPicList1), std::end(s.RefPicList1), shown(VA_INVALID_SURFACE, 0));

        if (!key)
        {
            s.RefPicList0[0] = shown(before, m_number - 1);
        }

        return s;
    }

    bool take(std::string* out)
    {
        const Va& va = m_card.va;
        void* bytes = nullptr;

        if (va.vaSyncSurface(m_card.d, m_surfaces[0]) != VA_STATUS_SUCCESS ||
            va.vaMapBuffer(m_card.d, m_coded, &bytes) != VA_STATUS_SUCCESS)
        {
            return false;
        }

        bool whole = true;

        for (const auto* s = static_cast<const VACodedBufferSegment*>(bytes); s;
             s = static_cast<const VACodedBufferSegment*>(s->next))
        {
            whole =
                whole && !(s->status & (VA_CODED_BUF_STATUS_SLICE_OVERFLOW_MASK | VA_CODED_BUF_STATUS_BAD_BITSTREAM));

            if (s->buf)
            {
                out->append(static_cast<const char*>(s->buf), s->size);
            }
        }

        va.vaUnmapBuffer(m_card.d, m_coded);
        return whole && !out->empty();
    }

    const Card& m_card;
    const H264Headers m_headers;
    const int m_width, m_height;
    std::array<VASurfaceID, 3> m_surfaces{}; // what goes in, and two pictures as the viewer has them, in turn
    bool m_made = false;
    VAContextID m_context = VA_INVALID_ID;
    VABufferID m_coded = VA_INVALID_ID;
    VAImage m_image = []
    {
        VAImage i{};
        i.image_id = VA_INVALID_ID;
        return i;
    }();
    int m_turn = 0;
    std::uint32_t m_number = 0, m_keys = 0;
};

class CardEncoder final : public Encoder
{
public:
    explicit CardEncoder(std::unique_ptr<Card> card)
        : m_card(std::move(card))
    {}

    Codec codec() const override { return Codec::H264; }

    void configure(const EncodeSettings& s) override { m_settings = s; }

    std::optional<Packet> encode(const Frame& f, bool key, std::string* err) override
    {
        const int w = f.image->width() & ~1, h = f.image->height() & ~1;

        if (!Codecs::validSize(w, h) || !f.image->pixels())
        {
            *err = "the picture cannot be encoded";
            return std::nullopt;
        }

        if (!m_stream || !m_stream->is(w, h))
        {
            m_stream = std::make_unique<Stream>(*m_card, w, h);

            if (!m_stream->begin())
            {
                m_stream.reset();
                *err = "the graphics card has no H.264 encoder for this size";
                return std::nullopt;
            }

            key = true;
        }

        Packet p
        {
            Codec::H264,
            key,
            w,
            h,
            {}
        };

        if (!m_stream->encode(*f.image, key, m_settings, &p.data))
        {
            m_stream.reset();
            *err = "the graphics card could not encode";
            return std::nullopt;
        }

        const auto units = AnnexB::units(p.data);
        if (key && std::none_of(units.begin(), units.end(),
                                [](std::string_view u)
                                {
                                    return AnnexB::type(u) == 7;
                                }))
        {
            p.data.insert(0, m_stream->sets());
        }

        return p;
    }

private:
    std::unique_ptr<Card> m_card;
    std::unique_ptr<Stream> m_stream; // before the card
    EncodeSettings m_settings;
};

} // namespace

std::unique_ptr<Encoder> VaEncoder::make()
{
    auto card = Card::open();
    return card ? std::make_unique<CardEncoder>(std::move(card)) : nullptr;
}

} // namespace updraft::desk
