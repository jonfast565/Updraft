#include "WindowsVersion.h"

#include "Bytes.h"

#include "updraft/base/Text.h"

namespace updraft::packager
{

using base::Text;

WindowsVersion WindowsVersion::read(const WindowsResources& resources)
{
    WindowsVersion version;

    version.parse(resources.block(WindowsResources::kVersion));
    return version;
}

void WindowsVersion::parse(std::string_view block)
{
    if (block.empty())
    {
        return;
    }

    name = text(block, u"ProductName");
    company = text(block, u"CompanyName");
    version = text(block, u"ProductVersion");

    if (!version.empty())
    {
        return;
    }

    const std::size_t fixed = block.find("\xBD\x04\xEF\xFE");

    if (fixed == std::string_view::npos)
    {
        return;
    }

    const Bytes currentText(block);
    const auto high = currentText.u32(fixed + 16);
    const auto low = currentText.u32(fixed + 20);

    if (!high || !low)
    {
        return;
    }

    version = std::to_string(*high >> 16) + "." + std::to_string(*high & 0xffff) + "." + std::to_string(*low >> 16) +
              "." + std::to_string(*low & 0xffff);
}

// Each text is its key, a zero, padding to four bytes and the value, a zero again.
std::string WindowsVersion::text(std::string_view block, std::u16string_view key)
{
    std::string wanted;

    for (const char16_t c : key)
    {
        wanted.append({ char(c & 0xff), char(c >> 8) });
    }

    wanted.append(2, '\0');

    std::size_t at = block.find(wanted);

    if (at == std::string_view::npos)
    {
        return {};
    }

    at = (at + wanted.size() + 3) & ~std::size_t(3);

    const Bytes text(block);
    std::u16string value;

    for (auto c = text.u16(at); c && *c != 0 && value.size() < 200; c = text.u16(at += 2))
    {
        value += char16_t(*c);
    }

    return Text::trimmedUnicode(Text::fromUtf16(value));
}

} // namespace updraft::packager
