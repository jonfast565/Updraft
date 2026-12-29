#include "updraft/package/GzipCompressor.h"

#include <string>
#include <zlib.h>

namespace updraft::pkg
{

struct GzipCompressor::Impl
{
    z_stream z{};
    gz_header head{};
    std::string out = std::string(64 * 1024, '\0');
    bool ready = false;

    ~Impl() { deflateEnd(&z); }
};

GzipCompressor::GzipCompressor(int level)
    : d(std::make_unique<Impl>())
{
    constexpr int kUnknownSystem = 255;

    d->head.os = kUnknownSystem;
    d->ready = deflateInit2(&d->z, level < 0 || level > 9 ? 9 : level, Z_DEFLATED, 16 + MAX_WBITS, 9,
                            Z_DEFAULT_STRATEGY) == Z_OK &&
               deflateSetHeader(&d->z, &d->head) == Z_OK;
}

GzipCompressor::~GzipCompressor() = default;

bool GzipCompressor::step(std::string_view data, bool end, const Sink& sink)
{
    if (m_failed || !d->ready)
    {
        return false;
    }

    d->z.next_in = reinterpret_cast<Bytef*>(const_cast<char*>(data.data()));
    d->z.avail_in = uInt(data.size());

    for (;;)
    {
        d->z.next_out = reinterpret_cast<Bytef*>(d->out.data());
        d->z.avail_out = uInt(d->out.size());

        const int currentDeflate = deflate(&d->z, end ? Z_FINISH : Z_NO_FLUSH);

        const std::size_t n = d->out.size() - d->z.avail_out;
        if (currentDeflate == Z_STREAM_ERROR || (n > 0 && !sink(std::string_view(d->out.data(), n))))
        {
            m_failed = true;
            return false;
        }

        if (end ? currentDeflate == Z_STREAM_END : d->z.avail_out > 0)
        {
            return true;
        }
    }
}

bool GzipCompressor::write(std::string_view data, const Sink& sink)
{
    return data.empty() || step(data, false, sink);
}

bool GzipCompressor::finish(const Sink& sink)
{
    return step({}, true, sink);
}

} // namespace updraft::pkg
