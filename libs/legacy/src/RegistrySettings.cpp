#include "updraft/legacy/RegistrySettings.h"

#include "updraft/base/Crypto.h"
#include "updraft/base/Text.h"

#include <charconv>

namespace updraft::legacy
{

using base::Crypto;
using base::Json;
using base::Text;
using Is = SystemState::Is;

std::string RegistrySettings::key(const SystemItem& item) const
{
    return "HKLM\\" + native(item.path);
}

RegValue RegistrySettings::wanted(const SystemItem& item) const
{
    constexpr std::uint32_t kMulti = 7;

    if (item.type == "dword" || item.type == "qword")
    {
        std::uint64_t n = 0;

        std::from_chars(item.text.data(), item.text.data() + item.text.size(), n);
        return RegValue::number(n, item.type == "qword");
    }

    if (item.type != "multi")
    {
        return RegValue::text(native(item.text), item.type == "expand");
    }

    RegValue value
    {
        kMulti,
        {}
    };

    for (const std::string& line : Text::split(native(item.text), '\n'))
    {
        if (!line.empty())
        {
            value.bytes += line + '\0';
        }
    }

    value.bytes += '\0';
    return value;
}

SystemPart::Seen RegistrySettings::look(const SystemItem& item)
{
    const RegValue be = wanted(item);
    const auto is = m_registry.read(key(item), native(item.key));
    const Json now = is ? Json().set("type", std::int64_t(is->type)).set("bytes", Crypto::toBase64(is->bytes)) : Json();

    // Some programs write a text without the zero at its end.
    const bool text = be.type == RegValue::kText || be.type == RegValue::kExpand;
    const bool same = is && is->type == be.type && (text ? is->shown() == be.shown() : is->bytes == be.bytes);

    return { { same ? Is::InPlace : Is::Differs, "" }, now };
}

SystemPart::Done RegistrySettings::apply(const SystemItem& item, const Json&)
{
    const bool ok = m_registry.write(key(item), native(item.key), wanted(item));

    return { ok, ok ? "" : "failed" };
}

SystemPart::Done RegistrySettings::restore(const SystemItem& item, const Json& before)
{
    const std::string where = key(item);
    const std::string name = native(item.key);

    if (!before.isObject())
    {
        const bool gone = !m_registry.read(where, name) || m_registry.remove(where, name);

        return { gone, gone ? "" : "failed" };
    }

    const auto bytes = Crypto::fromBase64Up(before["bytes"].asString(), 2 << 20);
    const bool ok = bytes && m_registry.write(where, name, { std::uint32_t(before["type"].asInt()), *bytes });

    return { ok, ok ? "" : "failed" };
}

} // namespace updraft::legacy
