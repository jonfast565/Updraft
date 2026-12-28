#include "updraft/package/ZstdCompressor.h"

#include <zstd.h>

namespace updraft::pkg
{

struct ZstdCompressor::Impl
{
    ZSTD_CCtx* ctx = ZSTD_createCCtx();
    std::string out = std::string(ZSTD_CStreamOutSize(), '\0');

    ~Impl() { ZSTD_freeCCtx(ctx); }
};

ZstdCompressor::ZstdCompressor(int level)
    : d(std::make_unique<Impl>())
{
    ZSTD_CCtx_setParameter(d->ctx, ZSTD_c_compressionLevel, level);
    ZSTD_CCtx_setParameter(d->ctx, ZSTD_c_checksumFlag, 1); // frame checksum catches corruption early
}

ZstdCompressor::~ZstdCompressor() = default;

bool ZstdCompressor::step(std::string_view data, bool end, const Sink& sink)
{
    if (m_failed)
    {
        return false;
    }

    ZSTD_inBuffer in{ data.data(), data.size(), 0 };
    const ZSTD_EndDirective mode = end ? ZSTD_e_end : ZSTD_e_continue;
    for (;;)
    {
        ZSTD_outBuffer ob{ d->out.data(), d->out.size(), 0 };
        const size_t rem = ZSTD_compressStream2(d->ctx, &ob, &in, mode);

        if (ZSTD_isError(rem) || (ob.pos > 0 && !sink(std::string_view(d->out.data(), ob.pos))))
        {
            m_failed = true;
            return false;
        }

        if (end ? rem == 0 : in.pos == in.size)
        {
            return true;
        }
    }
}

bool ZstdCompressor::write(std::string_view data, const Sink& sink)
{
    return step(data, false, sink);
}

bool ZstdCompressor::finish(const Sink& sink)
{
    return step({}, true, sink);
}

std::string ZstdCompressor::compress(std::string_view in, int level)
{
    std::string out;
    ZstdCompressor compressor(level);

    const auto sink = [&](std::string_view b)
    {
        out += b;
        return true;
    };

    compressor.write(in, sink);
    compressor.finish(sink);
    return out;
}

} // namespace updraft::pkg
