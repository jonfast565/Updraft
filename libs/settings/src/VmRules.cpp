#include "VmRules.h"

#include "updraft/base/Text.h"

#include <algorithm>

namespace updraft::settings
{

bool VmRules::ends(const std::string& file, std::initializer_list<const char*> with)
{
    const std::string low = base::Text::lower(file);

    const auto matches = [&](const char* e)
    {
        return low.ends_with(e);
    };

    return std::any_of(with.begin(), with.end(), matches);
}

std::string VmRules::volume(const std::string& t)
{
    const std::size_t at = t.find(":import/");
    const std::string file = at == std::string::npos ? "" : t.substr(at + 8);
    const bool image = file.ends_with(".qcow2") || file.ends_with(".raw") || file.ends_with(".vmdk");
    const std::size_t dot = file.rfind('.');
    const bool good = image && word(t.substr(0, at)) && word(file.substr(0, dot));

    return good ? "" : "<storage>:import/<file>, a .qcow2, .raw or .vmdk.";
}

bool VmRules::named(const std::string& t, const std::string& prefix, std::size_t most)
{
    if (!t.starts_with(prefix))
    {
        return false;
    }

    const std::string rest = t.substr(prefix.size());

    const auto matches = [](char c)
    {
        return static_cast<unsigned char>(c) < 0x20 || c == 0x7f;
    };

    return !rest.empty() && rest.size() <= most && std::none_of(rest.begin(), rest.end(), matches);
}

} // namespace updraft::settings
