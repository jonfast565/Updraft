#include "updraft/package/Zstd.h"

#include <zstd.h>

namespace updraft::pkg {

struct ZstdCompressor::Impl {
    ZSTD_CCtx *ctx = ZSTD_createCCtx();
    QByteArray out = QByteArray(ZSTD_CStreamOutSize(), Qt::Uninitialized);
    ~Impl() { ZSTD_freeCCtx(ctx); }
};

ZstdCompressor::ZstdCompressor(int level) : d(std::make_unique<Impl>())
{
    ZSTD_CCtx_setParameter(d->ctx, ZSTD_c_compressionLevel, level);
    ZSTD_CCtx_setParameter(d->ctx, ZSTD_c_checksumFlag, 1);   // frame checksum catches corruption early
}
ZstdCompressor::~ZstdCompressor() = default;

static bool compressStep(ZSTD_CCtx *ctx, QByteArray &out, ZSTD_inBuffer &in, ZSTD_EndDirective mode,
                         const std::function<bool(const QByteArray &)> &sink, bool *failed)
{
    for (;;) {
        ZSTD_outBuffer ob{out.data(), size_t(out.size()), 0};
        const size_t rem = ZSTD_compressStream2(ctx, &ob, &in, mode);
        if (ZSTD_isError(rem)) { *failed = true; return false; }
        if (ob.pos > 0 && !sink(QByteArray(out.constData(), int(ob.pos)))) { *failed = true; return false; }
        if (mode == ZSTD_e_continue ? in.pos == in.size : rem == 0) return true;
    }
}

bool ZstdCompressor::write(const char *data, qint64 size, const std::function<bool(const QByteArray &)> &sink)
{
    if (m_failed) return false;
    ZSTD_inBuffer in{data, size_t(size), 0};
    return compressStep(d->ctx, d->out, in, ZSTD_e_continue, sink, &m_failed);
}

bool ZstdCompressor::finish(const std::function<bool(const QByteArray &)> &sink)
{
    if (m_failed) return false;
    ZSTD_inBuffer in{nullptr, 0, 0};
    return compressStep(d->ctx, d->out, in, ZSTD_e_end, sink, &m_failed);
}

struct ZstdDecompressor::Impl {
    ZSTD_DCtx *ctx = ZSTD_createDCtx();
    QByteArray out = QByteArray(ZSTD_DStreamOutSize(), Qt::Uninitialized);
    ~Impl() { ZSTD_freeDCtx(ctx); }
};

ZstdDecompressor::ZstdDecompressor() : d(std::make_unique<Impl>()) {}
ZstdDecompressor::~ZstdDecompressor() = default;

std::optional<Error> ZstdDecompressor::feed(const char *data, qint64 size, const std::function<bool(const char *, qint64)> &sink)
{
    ZSTD_inBuffer in{data, size_t(size), 0};
    while (in.pos < in.size) {
        if (m_frameDone) return Error(Error::Kind::Parse, QStringLiteral("unexpected data after the end of the compressed stream"));
        ZSTD_outBuffer ob{d->out.data(), size_t(d->out.size()), 0};
        const size_t r = ZSTD_decompressStream(d->ctx, &ob, &in);
        if (ZSTD_isError(r)) return Error(Error::Kind::Parse, QStringLiteral("corrupt compressed data: %1").arg(QLatin1String(ZSTD_getErrorName(r))));
        if (ob.pos > 0 && !sink(d->out.constData(), qint64(ob.pos))) return Error(Error::Kind::TooLarge, QStringLiteral("package is larger than the allowed limit"));
        m_midFrame = r != 0;
        if (r == 0) m_frameDone = true;
    }
    return std::nullopt;
}

QByteArray zstdCompress(const QByteArray &in, int level)
{
    QByteArray out;
    ZstdCompressor c(level);
    const auto sink = [&](const QByteArray &b) { out += b; return true; };
    c.write(in.constData(), in.size(), sink);
    c.finish(sink);
    return out;
}

} // namespace updraft::pkg
