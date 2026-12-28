#include "IconPainter.h"

#include "Ink.h"
#include "MacSystem.h"
#include "updraft/legacy/Files.h"
#include "updraft/legacy/SoftwareIcons.h"

#include <vector>

#include <Memory.h>

namespace updraft::macos9
{

using legacy::SoftwareIcons;

namespace
{

constexpr short kDither = 64; // Apple's ditherCopy, which Retro68's headers leave out
constexpr short kDirect = 16; // RGBDirect
constexpr int kPixMap = 0x8000;

}

bool IconPainter::colors()
{
    return MacSystem::color() && !MacSystem::before7();
} // System 7 brought pixels of 32 bits to all of them

const std::string& IconPainter::bytes(const legacy::View::Package& p)
{
    const std::string key = p.icon + p.top;

    if (const auto it = m_kept.find(key); it != m_kept.end())
    {
        return it->second;
    }

    if (m_kept.size() >= kMost)
    {
        m_kept.clear();
    }

    const legacy::Paths paths = m_host.paths();
    std::string why;
    std::string file;

    if (!p.icon.empty())
    {
        const std::string path = paths.join(paths.join(m_folder, SoftwareIcons::kFolder), SoftwareIcons::file(p.icon));
        if (legacy::Files::exists(m_host, path))
        {
            file = legacy::Files::read(m_host, path, SoftwareIcon::kPlainBytes, &why).value_or(std::string());
        }
    }

    return m_kept[key] = SoftwareIcons::picture(file, p.icon, p.top);
}

void IconPainter::draw(const legacy::View::Package& package, int side, Point at, RGBColor paper)
{
    const std::string picture =
        side == SoftwareIcon::kLarge ? SoftwareIcons::marked(bytes(package), package.mark()) : bytes(package);

    colors() ? colored(picture, side, at, paper) : dotted(picture, side, at);
}

// The window has colors of its own to write with, and CopyBits would mix them in.
void IconPainter::copy(BitMap* from, int side, Point at, short mode)
{
    GrafPtr port = nullptr;

    GetPort(&port);

    const Rect to = { at.v, at.h, short(at.v + side), short(at.h + side) };

    Ink::use(Ink::kBlack);

    RGBColor before = {};

    if (MacSystem::color())
    {
        GetBackColor(&before);

        RGBColor white = Ink::kWhite;

        RGBBackColor(&white);
    }

    CopyBits(from, &port->portBits, &from->bounds, &to, mode, nullptr);

    if (MacSystem::color())
    {
        RGBBackColor(&before);
    }
}

void IconPainter::colored(const std::string& bytes, int side, Point at, RGBColor paper)
{
    static const Handle table = NewHandleClear(16); // of no colors, which a map of direct pixels has to have

    if (!table)
    {
        return dotted(bytes, side, at);
    }

    const auto part = [](unsigned short c)
    {
        return std::uint8_t(c >> 8);
    };

    const std::string rgb = SoftwareIcons::on(
        bytes, side, { part(paper.red), part(paper.green), part(paper.blue), 255 }, SoftwareIcons::Colours::All);
    std::string pixels;

    pixels.reserve(rgb.size() / 3 * 4);

    for (std::size_t i = 0; i + 2 < rgb.size(); i += 3)
    {
        pixels.append(1, '\0').append(rgb, i, 3);
    }

    PixMap map = {};
    map.baseAddr = pixels.data();
    map.rowBytes = short(side * 4 | kPixMap);
    map.bounds = { 0, 0, short(side), short(side) };
    map.hRes = map.vRes = 72L << 16;
    map.pixelType = kDirect;
    map.pixelSize = 32;
    map.cmpCount = 3;
    map.cmpSize = 8;
    map.pmTable = reinterpret_cast<CTabHandle>(table);

    copy(reinterpret_cast<BitMap*>(&map), side, at, kDither);
}

void IconPainter::dotted(const std::string& bytes, int side, Point at)
{
    const std::string rgb =
        SoftwareIcons::on(bytes, side, { 255, 255, 255, 255 }, SoftwareIcons::Colours::BlackAndWhite);
    std::vector<unsigned char> bits(std::size_t(side) * std::size_t(side) / 8);

    for (std::size_t i = 0; i < rgb.size() / 3; ++i)
    {
        if (!rgb[i * 3])
        {
            bits[i / 8] |= static_cast<unsigned char>(0x80 >> i % 8);
        }
    }

    BitMap map =
    {
        reinterpret_cast<Ptr>(bits.data()),
        short(side / 8),
        {
            0,
            0,
            short(side),
            short(side)
        }
    };

    copy(&map, side, at, srcCopy);
}

} // namespace updraft::macos9
