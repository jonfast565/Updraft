#include "updraft/machine_facts/WindowsHost.h"

#include "updraft/base/Text.h"

namespace updraft::agent
{

using base::Json;
using base::Text;

Json WindowsHost::get(const std::string& key, const std::string& name) const
{
    uds::RegValue value;
    const std::string full = "HKLM\\" + key;

    if (registry->get(full, name, &value))
    {
        return Json().set("type", value.type).set("data", value.data);
    }

    return Json().set("none", registry->keyExists(full));
}

std::string WindowsHost::put(const std::string& key, const std::string& name, const Json& value) const
{
    std::string why;
    const std::string full = "HKLM\\" + key;

    if (!value.contains("none"))
    {
        return registry->set(full, name, { value["type"].asString(), value["data"].asString() }, &why) ? ""
               : why.empty()                                                                           ? "failed"
                                                                                                       : why;
    }

    if (!get(key, name).contains("none") && !registry->removeValue(full, name, &why))
    {
        return why.empty() ? "failed" : why;
    }

    if (!value["none"].asBool())
    {
        registry->removeKeyIfEmpty(full); // the key came with the value
    }

    return {};
}

std::optional<std::int64_t> WindowsHost::number(const std::string& key, const std::string& name) const
{
    std::int64_t n = 0;
    const Json answer = get(key, name);

    return answer["type"].asString() == "dword" && Text::toInt64(answer["data"].asString(), &n) ? std::optional(n)
                                                                                                : std::nullopt;
}

} // namespace updraft::agent
