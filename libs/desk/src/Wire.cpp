#include "updraft/desk/Wire.h"

#include "Decode.h"
#include "Encode.h"
#include "Reader.h"
#include "updraft/desk/Messages.h"

#include <cmath>

namespace updraft::desk
{

std::string Wire::encode(const Any& m)
{
    return std::visit(Encode{}, m);
}

std::optional<Wire::Any> Wire::decode(std::string_view bytes)
{
    if (bytes.empty() || bytes.size() > Messages::kMaxMessage)
    {
        return std::nullopt;
    }

    Reader reader(bytes);
    const int kind = reader.num<std::uint8_t>();
    auto any = Decode::any(kind, reader);

    return any && reader.done() ? std::move(any) : std::nullopt;
}

} // namespace updraft::desk
