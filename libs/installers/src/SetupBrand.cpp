#include "SetupBrand.h"

#include "updraft/base/Text.h"
#include "updraft/base/Version.h"
#include "updraft/pictures/Picture.h"

#include <algorithm>
#include <vector>

namespace updraft::installers
{

using base::Text;

namespace
{

constexpr std::size_t kSlot = 80; // characters

}

std::string SetupBrand::bytesOf(std::string_view utf8)
{
    std::string out;

    for (const char16_t unit : Text::toUtf16(utf8))
    {
        out += char(unit & 0xff);
        out += char(unit >> 8);
    }

    return out;
}

std::string SetupBrand::little(std::uint32_t number)
{
    std::string out;

    for (int i = 0; i < 4; ++i)
    {
        out += char(number >> (8 * i) & 0xff);
    }

    return out;
}

bool SetupBrand::fill(std::string* program, std::string_view mark, const std::string& text)
{
    const std::size_t at = program->find(bytesOf(mark));

    if (at == std::string::npos || program->size() - at < kSlot * 2)
    {
        return false;
    }

    std::string words = bytesOf(Text::leftUtf16(text, kSlot - 1));

    words.resize(kSlot * 2, '\0');
    program->replace(at, words.size(), words);
    return true;
}

bool SetupBrand::number(std::string* program, const std::string& version)
{
    static constexpr int kMost = 0xffff;
    const std::size_t at = program->find(little(0xfeef04bd));
    const auto parsed = base::Version::parse(version);

    if (at == std::string::npos || !parsed || program->size() - at < 24)
    {
        return false;
    }

    const auto part = [](int n)
    {
        return std::uint32_t(std::min(n, kMost));
    };

    const std::string both =
        little(part(parsed->major()) << 16 | part(parsed->minor())) + little(part(parsed->patch()) << 16);

    program->replace(at + 8, 16, both + both); // the file's and the product's
    return true;
}

std::string SetupBrand::pixels(const std::string& png, int side)
{
    std::string why;
    const auto whole = pictures::Picture::fromPng(png, &why);

    if (!whole)
    {
        return {};
    }

    const pictures::Picture small = whole->square(side);
    const int row = (side + 31) / 32 * 4;
    std::string colours;
    std::string mask;

    for (int y = side; y-- > 0;)
    {
        std::string bits(std::size_t(row), '\0');

        for (int x = 0; x < side; ++x)
        {
            for (const int channel : { 2, 1, 0, 3 })
            {
                colours += char(small.at(x, y, channel));
            }

            if (small.at(x, y, 3) < 128)
            {
                char& byte = bits[std::size_t(x / 8)];
                byte = char(byte | 0x80 >> x % 8);
            }
        }

        mask += bits;
    }

    return colours + mask;
}

bool SetupBrand::picture(std::string* program, const std::string& png, int side)
{
    constexpr std::size_t kHeader = 40;
    const auto size = std::uint32_t(side);
    const std::string start = little(kHeader) + little(size) + little(size * 2) + little(1 | 32 << 16);
    const std::size_t at = program->find(start);
    const std::string all = pixels(png, side);

    if (at == std::string::npos || all.empty() || program->size() - at < kHeader + all.size())
    {
        return false;
    }

    program->replace(at + kHeader, all.size(), all);
    return true;
}

std::string SetupBrand::put(const Layout& layout, std::string* program)
{
    const bool isDone = fill(program, "@@MAKER", layout.publisher) &&
                        fill(program, "@@ABOUT", Text::leftUtf16(layout.name, 70) + " Setup") &&
                        fill(program, "@@VERSION1", layout.version) && fill(program, "@@PRODUCT", layout.name) &&
                        fill(program, "@@VERSION2", layout.version) && number(program, layout.version);
    if (!isDone)
    {
        return "the setup program of this build is damaged";
    }

    for (const int side : { 16, 32, 48 })
    {
        if (!layout.icon.empty() && !picture(program, layout.icon, side))
        {
            return "the picture can't be put into the setup program";
        }
    }

    return {};
}

} // namespace updraft::installers
