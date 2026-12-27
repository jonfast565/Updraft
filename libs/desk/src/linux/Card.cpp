#include "Card.h"

#include "Va.h"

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
#include <cstddef>
#include <memory>
#include <string>

namespace updraft::desk
{

std::unique_ptr<Card> Card::open()
{
    const Va* va = Va::get();
    for (int i = 128; va && i < 136; ++i)
    {
        const int fd = ::open(("/dev/dri/renderD" + std::to_string(i)).c_str(), O_RDWR | O_CLOEXEC);

        if (fd < 0)
        {
            continue;
        }

        std::unique_ptr<Card> card(new Card(*va, fd));
        if (card->begin())
        {
            return card;
        }
    }

    return nullptr;
}

Card::~Card()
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

bool Card::begin()
{
    d = va.vaGetDisplayDRM(m_fd);

    if (!d)
    {
        return false;
    }

    va.vaSetErrorCallback(d, nullptr, nullptr);
    va.vaSetInfoCallback(d, nullptr, nullptr);

    int major = 0;
    int minor = 0;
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

bool Card::configure(VAEntrypoint e)
{
    std::array<VAConfigAttrib, 3> a
    {
        { { VAConfigAttribRTFormat, 0 }, { VAConfigAttribRateControl, 0 }, { VAConfigAttribEncPackedHeaders, 0 } }
    };

    if (va.vaGetConfigAttributes(d, VAProfileH264ConstrainedBaseline, e, a.data(), int(a.size())) != VA_STATUS_SUCCESS)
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

} // namespace updraft::desk
