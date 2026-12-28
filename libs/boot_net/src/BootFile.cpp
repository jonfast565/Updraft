#include "updraft/boot_net/BootFile.h"

#include "Reader.h"
#include "updraft/base/NetNames.h"

#include <cctype>

namespace updraft::boot_net
{

using base::Json;

bool BootFile::validName(std::string_view name)
{
    const auto ok = [](char c)
    {
        return std::isalnum(static_cast<unsigned char>(c)) || c == '.' || c == '_' || c == '-' || c == '+';
    };

    return !name.empty() && name.size() <= 255 && name.front() != '.' && std::ranges::all_of(name, ok);
}

bool BootFile::read(const Json& o, BootFile* out)
{
    if (o.isNull())
    {
        return true;
    }

    if (!o.isObject())
    {
        return false;
    }

    *out = { Reader::str(o["name"]), Reader::str(o["sha256"]) };

    return validName(out->name) && base::NetNames::sha256(out->sha256);
}

} // namespace updraft::boot_net
