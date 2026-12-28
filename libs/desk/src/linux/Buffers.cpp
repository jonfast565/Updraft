#include "Buffers.h"

#include "../H264Headers.h"

#include <va/va.h>
#include <va/va_drm.h>
#include <va/va_enc_h264.h>
#include <cstring>
#include <dlfcn.h>
#include <fcntl.h>
#include <unistd.h>

namespace updraft::desk
{

void Buffers::add(VABufferType type, const void* data, std::size_t size)
{
    VABufferID id = VA_INVALID_ID;

    m_ok = m_ok && m_card.va.vaCreateBuffer(m_card.d, m_context, type, unsigned(size), 1, const_cast<void*>(data),
                                            &id) == VA_STATUS_SUCCESS;

    if (m_ok)
    {
        m_all.push_back(id);
    }
}

void Buffers::header(VAEncPackedHeaderType type, const H264Headers::Bits& h)
{
    VAEncPackedHeaderParameterBuffer buffer{};
    buffer.type = type;
    buffer.bit_length = unsigned(h.count);
    buffer.has_emulation_bytes = 1;

    add(VAEncPackedHeaderParameterBufferType, buffer);
    add(VAEncPackedHeaderDataBufferType, h.bytes.data(), h.bytes.size());
}

} // namespace updraft::desk
