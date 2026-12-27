#include "updraft/terminal/Wire.h"

#include "Decode.h"
#include "Encode.h"

namespace updraft::terminal
{

std::string Wire::encode(const Any& m)
{
    return std::visit(Encode{}, m);
}

std::optional<Wire::Any> Wire::decode(std::string_view bytes)
{
    return Decode(bytes).message();
}

} // namespace updraft::terminal
