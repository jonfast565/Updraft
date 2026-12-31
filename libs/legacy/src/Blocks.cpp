#include "Blocks.h"

#include "updraft/stuffit/Stream.h"

#include <functional>
#include <string_view>
#include <vector>

namespace updraft::legacy
{

Blocks::End Blocks::each(Stream& in, const std::function<bool(std::string_view)>& use)
{
    std::vector<char> block(32 * 1024);
    for (;;)
    {
        const std::ptrdiff_t n = in.read(block.data(), block.size());

        if (n < 0)
        {
            return End::Error;
        }

        if (n == 0)
        {
            return End::All;
        }

        if (!use(std::string_view(block.data(), std::size_t(n))))
        {
            return End::Stopped;
        }
    }
}

} // namespace updraft::legacy
