#include "Lzw.h"

#include "LzwWords.h"

namespace updraft::legacy::stuffit
{

bool Lzw::unpack(PackedFork& in, ForkWriter& out)
{
    LzwWords words;
    int codes = 0; // with this many bits; they come in groups of eight
    while (out.wants())
    {
        const int bits = words.bits();
        const int code = int(in.lowBits(bits));

        if (!in.ok())
        {
            return false;
        }

        ++codes;

        if (code == LzwWords::kClear)
        {
            skipGroup(in, codes, bits);
            words.clear();
        }
        else if (!words.take(code, out))
        {
            return false;
        }

        if (words.bits() != bits || code == LzwWords::kClear)
        {
            codes = 0;
        }
    }

    return true;
}

void Lzw::skipGroup(PackedFork& in, int codes, int bits)
{
    for (; codes % 8 != 0; ++codes)
    {
        in.lowBits(bits);
    }
}

} // namespace updraft::legacy::stuffit
