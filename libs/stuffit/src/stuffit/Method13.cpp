// Method 13, "LZ+Huffman": https://github.com/mietek/theunarchiver/wiki/StuffItAlgorithm13
#include "Method13.h"

#include "CodeReader.h"
#include "Codes.h"
#include "Method13Tables.h"
#include "PrefixCode.h"

namespace updraft::legacy::stuffit
{

bool Method13::unpack(PackedFork& in, ForkWriter& out)
{
    Codes codes;

    if (!CodeReader(in).read(&codes))
    {
        return false;
    }

    const auto bit = [&in]
    {
        return in.lowBit();
    };

    const PrefixCode* now = &codes.afterByte;
    while (out.wants())
    {
        const int what = now->read(bit);

        if (what < 0 || what > 319 || !in.ok())
        {
            return false; // 320 ends the data, but some of it is missing
        }

        now = what < 256 ? &codes.afterByte : &codes.afterCopy;

        if (what < 256)
        {
            out.put(static_cast<unsigned char>(what));
            continue;
        }

        const std::uint32_t count = what < 318 ? std::uint32_t(what) - 253 : in.lowBits(what == 318 ? 10 : 15) + 65;
        const int bits = codes.distance.read(bit);

        if (bits < 0)
        {
            return false;
        }

        const std::uint32_t distance = bits == 0 ? 1 : (1u << (bits - 1)) + in.lowBits(bits - 1) + 1;

        if (!in.ok() || distance > 65536)
        {
            return false;
        }

        out.copy(distance, count);
    }

    return true;
}

} // namespace updraft::legacy::stuffit
