#include "updraft/package/Delta.h"

#include "updraft/base/Crypto.h"
#include "updraft/base/MappedFile.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <memory>
#include <optional>
#include <zstd.h>

namespace updraft::pkg
{

namespace fs = std::filesystem;
using base::Crypto;
using base::Error;
using base::Result;

namespace
{

constexpr char kMagic[5] = { 'U', 'D', 'L', 'T', 1 };
constexpr std::size_t kHeaderSize = 5 + 32 + 32 + 8 + 1;
constexpr int kMaxWindowLog = 30; // 1 GiB reference window: larger packages simply get no delta
constexpr std::size_t kChunk = 1 << 20;

Error ioError(std::string m)
{
    return Error(Error::Kind::Io, std::move(m));
}

struct CCtxFree
{
    void operator()(ZSTD_CCtx* c) const { ZSTD_freeCCtx(c); }
};

struct DCtxFree
{
    void operator()(ZSTD_DCtx* c) const { ZSTD_freeDCtx(c); }
};

int windowLogFor(std::int64_t baseSize, std::int64_t targetSize)
{
    int wl = 10;

    while (wl < kMaxWindowLog && (std::int64_t(1) << wl) < std::max(baseSize, targetSize) + 1)
    {
        ++wl;
    }

    return wl;
}

std::string headerBytes(const std::string& baseSha, const std::string& targetSha, std::int64_t targetSize,
                        int windowLog)
{
    std::string h(kMagic, sizeof kMagic);
    h += baseSha;
    h += targetSha;

    for (int i = 0; i < 8; ++i)
    {
        h += char((std::uint64_t(targetSize) >> (8 * i)) & 0xff);
    }

    h += char(windowLog);
    return h;
}

std::uint64_t readLe64(const char* p)
{
    std::uint64_t v = 0;

    for (int i = 7; i >= 0; --i)
    {
        v = (v << 8) | static_cast<unsigned char>(p[i]);
    }

    return v;
}

Result<DeltaInfo> parseHeader(const std::string& h)
{
    if (h.size() < kHeaderSize || std::memcmp(h.data(), kMagic, sizeof kMagic) != 0)
    {
        return Error(Error::Kind::Parse, "not a package delta");
    }

    DeltaInfo i;
    i.baseSha256 = Crypto::toHex(std::string_view(h).substr(5, 32));
    i.targetSha256 = Crypto::toHex(std::string_view(h).substr(37, 32));
    const std::uint64_t size = readLe64(h.data() + 69);
    i.windowLog = static_cast<unsigned char>(h[77]);

    // targetSize bounds the output written before the final hash check (the agent also verified the delta's own hash
    // from the signed manifest before getting here); 9 GiB covers the largest package the reader accepts.
    if (size > (std::uint64_t(9) << 30) || i.windowLog < 10 || i.windowLog > kMaxWindowLog)
    {
        return Error(Error::Kind::Parse, "corrupt delta header");
    }

    i.targetSize = std::int64_t(size);
    return i;
}

std::string readHeader(std::ifstream& f)
{
    std::string h(kHeaderSize, '\0');
    f.read(h.data(), std::streamsize(h.size()));
    h.resize(size_t(f.gcount()));
    return h;
}

// Writes the rebuilt target into `part`, hashing as it goes; removed again on any failure.
class PartFile
{
public:
    explicit PartFile(std::string path)
        : m_path(std::move(path))
    {}

    ~PartFile()
    {
        if (!m_kept)
        {
            discard();
        }
    }

    bool open()
    {
        std::error_code ec;
        fs::remove(m_path, ec); // never write through something that was left (or planted) under this name
        m_f.reset(std::fopen(m_path.c_str(), "wbx"));
        return bool(m_f);
    }

    bool write(std::string_view d)
    {
        m_hash.add(d);
        return std::fwrite(d.data(), 1, d.size(), m_f.get()) == d.size();
    }

    bool close() { return std::fclose(m_f.release()) == 0; }

    std::string digestHex() { return Crypto::toHex(m_hash.finish()); }

    bool moveTo(const std::string& dest)
    {
        std::error_code ec;
        fs::rename(m_path, dest, ec); // replaces an existing target
        m_kept = !ec;
        return m_kept;
    }

    const std::string& path() const { return m_path; }

private:
    struct Closer
    {
        void operator()(std::FILE* f) const { std::fclose(f); }
    };

    void discard()
    {
        m_f.reset();
        std::error_code ec;
        fs::remove(m_path, ec);
    }

    std::string m_path;
    std::unique_ptr<std::FILE, Closer> m_f;
    base::Sha256 m_hash;
    bool m_kept = false;
};

std::optional<Error> compressTarget(ZSTD_CCtx* cctx, std::ifstream& target, std::ofstream& out,
                                    const std::string& outPath)
{
    std::string in(kChunk, '\0'), ob(ZSTD_CStreamOutSize(), '\0');
    for (bool last = false; !last;)
    {
        target.read(in.data(), std::streamsize(in.size()));

        if (target.bad())
        {
            return ioError("read error on the target package");
        }

        const size_t n = size_t(target.gcount());
        last = n == 0;

        ZSTD_inBuffer ib{ in.data(), n, 0 };
        for (;;)
        {
            ZSTD_outBuffer o{ ob.data(), ob.size(), 0 };
            const size_t rem = ZSTD_compressStream2(cctx, &o, &ib, last ? ZSTD_e_end : ZSTD_e_continue);

            if (ZSTD_isError(rem))
            {
                return ioError(std::string("zstd: ") + ZSTD_getErrorName(rem));
            }

            if (o.pos && !out.write(ob.data(), std::streamsize(o.pos)))
            {
                return ioError("write failed for " + outPath);
            }

            if (last ? rem == 0 : ib.pos == ib.size)
            {
                break;
            }
        }
    }

    return std::nullopt;
}

std::optional<Error> decompressInto(ZSTD_DCtx* dctx, std::ifstream& df, PartFile& out, std::int64_t limit,
                                    std::int64_t* written)
{
    std::string in(kChunk, '\0'), ob(ZSTD_DStreamOutSize(), '\0');
    for (;;)
    {
        df.read(in.data(), std::streamsize(in.size()));

        if (df.bad())
        {
            return ioError("read error on the delta");
        }

        const size_t n = size_t(df.gcount());

        if (n == 0)
        {
            return Error(Error::Kind::Parse, "truncated delta");
        }

        ZSTD_inBuffer ib{ in.data(), n, 0 };
        while (ib.pos < ib.size)
        {
            ZSTD_outBuffer o{ ob.data(), ob.size(), 0 };
            const size_t r = ZSTD_decompressStream(dctx, &o, &ib);

            if (ZSTD_isError(r))
            {
                return Error(Error::Kind::Parse, std::string("corrupt delta: ") + ZSTD_getErrorName(r));
            }

            *written += std::int64_t(o.pos);

            if (*written > limit)
            {
                return Error(Error::Kind::SizeMismatch, "delta expands beyond the declared size");
            }

            if (o.pos && !out.write(std::string_view(ob.data(), o.pos)))
            {
                return ioError("write failed for " + out.path());
            }

            if (r == 0)
            {
                return std::nullopt;
            }
        }
    }
}

} // namespace

Result<DeltaInfo> Delta::readInfo(const std::string& deltaPath)
{
    std::ifstream f(deltaPath, std::ios::binary);

    if (!f)
    {
        return ioError("cannot read " + deltaPath);
    }

    return parseHeader(readHeader(f));
}

Result<DeltaInfo> Delta::make(const std::string& basePath, const std::string& targetPath, const std::string& outPath,
                              int level)
{
    std::int64_t baseSize = 0, targetSize = 0;
    const auto baseSha = base::Sha256::file(basePath, &baseSize);

    if (!baseSha)
    {
        return ioError("cannot read " + basePath);
    }

    const auto targetSha = base::Sha256::file(targetPath, &targetSize);

    if (!targetSha)
    {
        return ioError("cannot read " + targetPath);
    }

    if (baseSize == 0 || targetSize == 0)
    {
        return ioError("empty package");
    }

    const int wl = windowLogFor(baseSize, targetSize);

    base::MappedFile baseMap;

    if (!baseMap.open(basePath))
    {
        return ioError("cannot map " + basePath);
    }

    std::ifstream target(targetPath, std::ios::binary);

    if (!target)
    {
        return ioError("cannot read " + targetPath);
    }

    std::unique_ptr<ZSTD_CCtx, CCtxFree> cctx(ZSTD_createCCtx());
    ZSTD_CCtx_setParameter(cctx.get(), ZSTD_c_compressionLevel, level);
    ZSTD_CCtx_setParameter(cctx.get(), ZSTD_c_windowLog, wl);
    ZSTD_CCtx_setParameter(cctx.get(), ZSTD_c_enableLongDistanceMatching, 1);
    ZSTD_CCtx_setParameter(cctx.get(), ZSTD_c_checksumFlag, 1);
    ZSTD_CCtx_setPledgedSrcSize(cctx.get(), std::uint64_t(targetSize));

    if (ZSTD_isError(ZSTD_CCtx_refPrefix(cctx.get(), baseMap.data().data(), baseMap.size())))
    {
        return ioError("zstd: cannot use the base package as reference");
    }

    // written next to the target and renamed into place only when complete
    const std::string tmp = outPath + ".part";
    std::error_code ec;
    fs::remove(tmp, ec);
    std::optional<Error> err;

    {
        std::ofstream out(tmp, std::ios::binary | std::ios::trunc);

        if (!out)
        {
            return ioError("cannot write " + outPath);
        }

        const std::string header = headerBytes(*baseSha, *targetSha, targetSize, wl);
        out.write(header.data(), std::streamsize(header.size()));
        err = compressTarget(cctx.get(), target, out, outPath);
        out.close();

        if (!err && !out)
        {
            err = ioError("cannot finalize " + outPath);
        }
    }

    if (!err)
    {
        fs::rename(tmp, outPath, ec);
    }

    if (!err && ec)
    {
        err = ioError("cannot finalize " + outPath + ": " + ec.message());
    }

    if (err)
    {
        fs::remove(tmp, ec);
        return *err;
    }

    return DeltaInfo{ Crypto::toHex(*baseSha), Crypto::toHex(*targetSha), targetSize, wl };
}

Result<DeltaInfo> Delta::apply(const std::string& basePath, const std::string& deltaPath, const std::string& outPath)
{
    std::ifstream df(deltaPath, std::ios::binary);

    if (!df)
    {
        return ioError("cannot read " + deltaPath);
    }

    auto info = parseHeader(readHeader(df));

    if (!info)
    {
        return info.error();
    }

    const auto baseSha = base::Sha256::file(basePath);

    if (!baseSha)
    {
        return ioError("cannot read " + basePath);
    }

    if (Crypto::toHex(*baseSha) != info->baseSha256)
    {
        return Error(Error::Kind::HashMismatch, "the delta was built for a different base package");
    }

    base::MappedFile baseMap;

    if (!baseMap.open(basePath))
    {
        return ioError("cannot map " + basePath);
    }

    std::unique_ptr<ZSTD_DCtx, DCtxFree> dctx(ZSTD_createDCtx());
    ZSTD_DCtx_setParameter(dctx.get(), ZSTD_d_windowLogMax, info->windowLog);

    if (ZSTD_isError(ZSTD_DCtx_refPrefix(dctx.get(), baseMap.data().data(), baseMap.size())))
    {
        return ioError("zstd: cannot use the base package as reference");
    }

    PartFile part(outPath + ".part");

    if (!part.open())
    {
        return ioError("cannot write " + part.path());
    }

    std::int64_t written = 0;

    if (auto e = decompressInto(dctx.get(), df, part, info->targetSize, &written))
    {
        return *e;
    }

    if (!part.close())
    {
        return ioError("write failed for " + part.path());
    }

    if (written != info->targetSize)
    {
        return Error(Error::Kind::SizeMismatch, "delta produced " + std::to_string(written) + " bytes, expected " +
                                                    std::to_string(info->targetSize));
    }

    if (part.digestHex() != info->targetSha256)
    {
        return Error(Error::Kind::HashMismatch, "rebuilt package does not match the delta's target hash");
    }

    if (!part.moveTo(outPath))
    {
        return ioError("cannot move " + outPath + " into place");
    }

    return *info;
}

} // namespace updraft::pkg
