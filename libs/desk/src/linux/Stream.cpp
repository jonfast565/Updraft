#include "Stream.h"

#include "../H264Headers.h"
#include "Buffers.h"
#include "Va.h"
#include "updraft/desk/EncodeSettings.h"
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
#include <string_view>

namespace updraft::desk
{

Stream::~Stream()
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

bool Stream::begin()
{
    const Va& va = m_card.va;
    const unsigned w = unsigned(m_headers.blocksAcross() * 16);
    const unsigned h = unsigned(m_headers.blocksDown() * 16);

    m_made = va.vaCreateSurfaces(m_card.d, VA_RT_FORMAT_YUV420, w, h, m_surfaces.data(), unsigned(m_surfaces.size()),
                                 nullptr, 0) == VA_STATUS_SUCCESS;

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

    return va.vaCreateBuffer(m_card.d, m_context, VAEncCodedBufferType, w * h * 3 / 2 + 65'536, 1, nullptr, &m_coded) ==
           VA_STATUS_SUCCESS;
}

bool Stream::encode(const Image& picture, bool key, const EncodeSettings& s, std::string* out)
{
    if (key)
    {
        m_number = 0;
        ++m_keys;
    }

    const VASurfaceID made = m_surfaces[1 + m_turn];
    const VASurfaceID before = m_surfaces[2 - m_turn];

    if (!upload(picture) || m_card.va.vaBeginPicture(m_card.d, m_context, m_surfaces[0]) != VA_STATUS_SUCCESS)
    {
        return false;
    }

    Buffers buffers(m_card, m_context);

    describe(&buffers, key, s, made, before);

    const bool drawn = buffers.render();
    if (m_card.va.vaEndPicture(m_card.d, m_context) != VA_STATUS_SUCCESS || !drawn || !take(out))
    {
        return false;
    }

    m_turn = 1 - m_turn;
    ++m_number;
    return true;
}

bool Stream::upload(const Image& p)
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

void Stream::fill(std::uint8_t* plane, int stride, int rows, int all, int step) const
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

void Stream::describe(Buffers* b, bool key, const EncodeSettings& s, VASurfaceID made, VASurfaceID before) const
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

VAEncSequenceParameterBufferH264 Stream::sequence(const EncodeSettings& s) const
{
    VAEncSequenceParameterBufferH264 h264{};
    h264.level_idc = std::uint8_t(m_headers.level());
    h264.intra_period = h264.intra_idr_period = 1u << 20; // key pictures come when they are asked for
    h264.ip_period = 1;
    h264.bits_per_second = m_card.holdsRate() ? unsigned(s.bitrate) : 0;
    h264.max_num_ref_frames = 1;
    h264.picture_width_in_mbs = std::uint16_t(m_headers.blocksAcross());
    h264.picture_height_in_mbs = std::uint16_t(m_headers.blocksDown());
    h264.seq_fields.bits.chroma_format_idc = 1;
    h264.seq_fields.bits.frame_mbs_only_flag = 1;
    h264.seq_fields.bits.direct_8x8_inference_flag = 1;
    h264.seq_fields.bits.log2_max_frame_num_minus4 = H264Headers::kFrameNumBits - 4;
    h264.seq_fields.bits.pic_order_cnt_type = 2;
    const int right = m_headers.blocksAcross() * 16 - m_width;
    const int bottom = m_headers.blocksDown() * 16 - m_height;
    h264.frame_cropping_flag = right || bottom;
    h264.frame_crop_right_offset = unsigned(right / 2);
    h264.frame_crop_bottom_offset = unsigned(bottom / 2);

    return h264;
}

void Stream::rate(Buffers* b, const EncodeSettings& s)
{
    VAEncMiscParameterRateControl control{};
    control.bits_per_second = unsigned(s.bitrate);
    control.target_percentage = 100;
    control.window_size = 500; // milliseconds
    control.initial_qp = H264Headers::kQp;

    b->misc(VAEncMiscParameterTypeRateControl, control);

    VAEncMiscParameterFrameRate rate{};
    rate.framerate = unsigned(std::max(1, s.fps));

    b->misc(VAEncMiscParameterTypeFrameRate, rate);

    VAEncMiscParameterHRD hrd{};
    hrd.buffer_size = unsigned(s.bitrate / 2);
    hrd.initial_buffer_fullness = hrd.buffer_size * 3 / 4;

    b->misc(VAEncMiscParameterTypeHRD, hrd);
}

VAPictureH264 Stream::shown(VASurfaceID id, std::uint32_t number) const
{
    VAPictureH264 h264{};
    h264.picture_id = id;
    h264.frame_idx = number % (1u << H264Headers::kFrameNumBits);
    h264.flags = id == VA_INVALID_SURFACE ? VA_PICTURE_H264_INVALID : VA_PICTURE_H264_SHORT_TERM_REFERENCE;
    h264.TopFieldOrderCnt = h264.BottomFieldOrderCnt = id == VA_INVALID_SURFACE ? 0 : int(number * 2);

    return h264;
}

VAEncPictureParameterBufferH264 Stream::picture(bool key, VASurfaceID made, VASurfaceID before) const
{
    VAEncPictureParameterBufferH264 h264{};
    h264.CurrPic = shown(made, m_number);
    h264.CurrPic.flags = 0;

    std::fill(std::begin(h264.ReferenceFrames), std::end(h264.ReferenceFrames), shown(VA_INVALID_SURFACE, 0));

    if (!key)
    {
        h264.ReferenceFrames[0] = shown(before, m_number - 1);
    }

    h264.coded_buf = m_coded;
    h264.frame_num = std::uint16_t(h264.CurrPic.frame_idx);
    h264.pic_init_qp = H264Headers::kQp;
    h264.pic_fields.bits.idr_pic_flag = key;
    h264.pic_fields.bits.reference_pic_flag = 1;
    h264.pic_fields.bits.deblocking_filter_control_present_flag = 1;
    return h264;
}

VAEncSliceParameterBufferH264 Stream::slice(bool key, VASurfaceID before) const
{
    VAEncSliceParameterBufferH264 h264{};
    h264.num_macroblocks = unsigned(m_headers.blocksAcross() * m_headers.blocksDown());
    h264.macroblock_info = VA_INVALID_ID;
    h264.slice_type = key ? 7 : 5;
    h264.idr_pic_id = std::uint16_t(m_keys & 1);

    std::fill(std::begin(h264.RefPicList0), std::end(h264.RefPicList0), shown(VA_INVALID_SURFACE, 0));
    std::fill(std::begin(h264.RefPicList1), std::end(h264.RefPicList1), shown(VA_INVALID_SURFACE, 0));

    if (!key)
    {
        h264.RefPicList0[0] = shown(before, m_number - 1);
    }

    return h264;
}

bool Stream::take(std::string* out)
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
        whole = whole && !(s->status & (VA_CODED_BUF_STATUS_SLICE_OVERFLOW_MASK | VA_CODED_BUF_STATUS_BAD_BITSTREAM));

        if (s->buf)
        {
            out->append(static_cast<const char*>(s->buf), s->size);
        }
    }

    va.vaUnmapBuffer(m_card.d, m_coded);
    return whole && !out->empty();
}

} // namespace updraft::desk
