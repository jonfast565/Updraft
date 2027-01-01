#include "updraft/files/Wire.h"

#include "Decode.h"
#include "Encode.h"

namespace updraft::files
{

std::string Wire::encode(const Any& m)
{
    Encode encode(m.index());

    std::visit(encode, m);
    return encode.take();
}

std::optional<Wire::Any> Wire::decode(std::string_view bytes)
{
    return Decode(bytes).message();
}

} // namespace updraft::files
