#include "StoredZstd.h"

#include <cstddef>
#include <cstdio>
#include <string>
#include <string_view>

namespace updraft::legacy
{

std::string StoredZstd::of(std::string_view data)
{
    constexpr std::size_t kBlock = 128 * 1024;
    std::string out("\x28\xb5\x2f\xfd\x00\x38", 6); // the mark, no extras, a window of 128 KiB

    do
    {
        const std::string_view block = data.substr(0, kBlock);

        data.remove_prefix(block.size());

        const std::size_t head = block.size() << 3 | (data.empty() ? 1 : 0);
        for (int shift = 0; shift < 24; shift += 8)
        {
            out += char(head >> shift & 0xff);
        }

        out += block;
    } while (!data.empty());

    return out;
}

} // namespace updraft::legacy
