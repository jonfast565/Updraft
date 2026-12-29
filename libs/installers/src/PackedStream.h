// +--------------------------------------------------------------------------------------------------+
// | File:        PackedStream.h                                                                      |
// | Description: A file that is written piece by piece, packed with gzip on the way when that is     |
// |              wanted, and measured.                                                               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-29                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Sha256.h"
#include "updraft/package/GzipCompressor.h"

#include <cstdint>
#include <fstream>
#include <memory>
#include <string>
#include <string_view>

namespace updraft::installers
{

// A file that is written piece by piece, packed with gzip on the way when that is wanted, and measured.
class PackedStream
{
public:
    enum class Packing
    {
        None,
        Stored, // gzip around the plain bytes
        Gzip
    };

    PackedStream(const std::string& file, Packing packing);

    bool put(std::string_view bytes);
    bool finish(); // false when anything could not be written

    std::int64_t plainSize() const { return m_plain; }

    std::int64_t size() const { return m_size; }

    std::string sha256() { return m_hash.finish(); } // raw, of what is in the file; once, after finish()

private:
    bool write(std::string_view bytes);

    std::ofstream m_out;
    std::unique_ptr<pkg::GzipCompressor> m_gzip;
    base::Sha256 m_hash;
    std::int64_t m_plain = 0;
    std::int64_t m_size = 0;
};

} // namespace updraft::installers
