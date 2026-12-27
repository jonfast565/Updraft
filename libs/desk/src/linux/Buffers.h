// +--------------------------------------------------------------------------------------------------+
// | File:        Buffers.h                                                                           |
// | Description: The buffers that describe one picture to the driver, given back together.           |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "../H264Headers.h"
#include "Card.h"

#include <va/va.h>
#include <va/va_drm.h>
#include <va/va_enc_h264.h>
#include <array>
#include <cstring>
#include <dlfcn.h>
#include <fcntl.h>
#include <unistd.h>
#include <vector>

namespace updraft::desk
{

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

    void add(VABufferType type, const void* data, std::size_t size);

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

    void header(VAEncPackedHeaderType type, const H264Headers::Bits& h);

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

} // namespace updraft::desk
