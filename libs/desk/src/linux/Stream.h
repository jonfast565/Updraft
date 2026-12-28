// +--------------------------------------------------------------------------------------------------+
// | File:        Stream.h                                                                            |
// | Description: The surfaces for pictures of one size.                                              |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "../H264Headers.h"
#include "Buffers.h"
#include "Card.h"
#include "updraft/desk/EncodeSettings.h"
#include "updraft/desk/Image.h"

#include <va/va.h>
#include <va/va_drm.h>
#include <va/va_enc_h264.h>
#include <array>
#include <cstring>
#include <dlfcn.h>
#include <fcntl.h>
#include <unistd.h>

namespace updraft::desk
{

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

    ~Stream();

    bool begin();

    bool is(int w, int h) const { return w == m_width && h == m_height; }

    bool encode(const Image& picture, bool key, const EncodeSettings& s, std::string* out);

    std::string sets() const { return m_headers.sets(); }

private:
    bool upload(const Image& p);

    // Blocks are whole: what is past the edge goes on like the edge, which costs the least.
    void fill(std::uint8_t* plane, int stride, int rows, int all, int step) const;

    void describe(Buffers* b, bool key, const EncodeSettings& s, VASurfaceID made, VASurfaceID before) const;

    VAEncSequenceParameterBufferH264 sequence(const EncodeSettings& s) const;

    static void rate(Buffers* b, const EncodeSettings& s);

    VAPictureH264 shown(VASurfaceID id, std::uint32_t number) const;

    VAEncPictureParameterBufferH264 picture(bool key, VASurfaceID made, VASurfaceID before) const;

    VAEncSliceParameterBufferH264 slice(bool key, VASurfaceID before) const;

    bool take(std::string* out);

    const Card& m_card;
    const H264Headers m_headers;
    const int m_width;
    const int m_height;
    std::array<VASurfaceID, 3> m_surfaces{}; // what goes in, and two pictures as the viewer has them, in turn
    bool m_made = false;
    VAContextID m_context = VA_INVALID_ID;
    VABufferID m_coded = VA_INVALID_ID;
    VAImage m_image = []
    {
        VAImage image{};
        image.image_id = VA_INVALID_ID;

        return image;
    }();
    int m_turn = 0;
    std::uint32_t m_number = 0;
    std::uint32_t m_keys = 0;
};

} // namespace updraft::desk
