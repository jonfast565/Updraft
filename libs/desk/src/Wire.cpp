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

    Reader r(bytes);
    const int kind = r.num<std::uint8_t>();
    auto m = Decode::any(kind, r);
    return m && r.done() ? std::move(m) : std::nullopt;
}

} // namespace updraft::desk
