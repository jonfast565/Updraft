#include "updraft/package/Zstd.h"

#include <zstd.h>

namespace updraft::pkg
{

using base::Error;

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
    ZstdCompressor c(level);
    const auto sink = [&](std::string_view b)
    {
        out += b;
        return true;
    };

    c.write(in, sink);
    c.finish(sink);
    return out;
}

struct ZstdDecompressor::Impl
{
    ZSTD_DCtx* ctx = ZSTD_createDCtx();
    std::string out = std::string(ZSTD_DStreamOutSize(), '\0');

    ~Impl() { ZSTD_freeDCtx(ctx); }
};

ZstdDecompressor::ZstdDecompressor()
    : d(std::make_unique<Impl>())
{}

ZstdDecompressor::~ZstdDecompressor() = default;

std::optional<Error> ZstdDecompressor::feed(std::string_view data, const std::function<bool(std::string_view)>& sink)
{
    ZSTD_inBuffer in{ data.data(), data.size(), 0 };
    while (in.pos < in.size)
    {
        if (m_frameDone)
        {
            return Error(Error::Kind::Parse, "unexpected data after the end of the compressed stream");
        }

        ZSTD_outBuffer ob{ d->out.data(), d->out.size(), 0 };
        const size_t r = ZSTD_decompressStream(d->ctx, &ob, &in);

        if (ZSTD_isError(r))
        {
            return Error(Error::Kind::Parse, std::string("corrupt compressed data: ") + ZSTD_getErrorName(r));
        }

        if (ob.pos > 0 && !sink(std::string_view(d->out.data(), ob.pos)))
        {
            return Error(Error::Kind::TooLarge, "package is larger than the allowed limit");
        }

        m_midFrame = r != 0;

        if (r == 0)
        {
            m_frameDone = true;
        }
    }

    return std::nullopt;
}

} // namespace updraft::pkg
