#include "Pictures.h"

#include "updraft/legacy/Files.h"
#include "updraft/legacy/SoftwareIcons.h"

#include <cstring>

namespace updraft::riscos
{

using legacy::SoftwareIcons;

std::string Pictures::bytes(const legacy::View::Package& package) const
{
    std::string why;
    const legacy::Paths paths = m_host.paths();
    const std::string file = package.icon.empty() ? std::string()
                                                  : paths.join(paths.join(m_folder, SoftwareIcons::kFolder),
                                                               SoftwareIcons::file(package.icon));
    const std::string found = !file.empty() && legacy::Files::exists(m_host, file)
                                  ? legacy::Files::read(m_host, file, SoftwareIcon::kPlainBytes, &why).value_or("")
                                  : std::string();

    return SoftwareIcons::picture(found, package.icon, package.top);
}

Pictures::Sprite& Pictures::of(const legacy::View::Package& package, int side)
{
    const std::string key = package.id + ":" + std::to_string(side) + ":" + std::to_string(int(package.mark()));

    const auto known = m_sprites.find(key);
    if (known != m_sprites.end())
    {
        return known->second;
    }

    constexpr SoftwareIcon::Pixel kWhite =
    {
        255,
        255,
        255,
        255
    };

    std::string picture = bytes(package);

    if (side == SoftwareIcon::kLarge)
    {
        picture = SoftwareIcons::marked(picture, package.mark());
    }

    return m_sprites[key] = made(SoftwareIcons::on(picture, side, kWhite, SoftwareIcons::Colours::All), side);
}

// A sprite area with one sprite of 32 bits for each point, without a mask: it lies on white already.
Pictures::Sprite Pictures::made(const std::string& rgb, int side)
{
    constexpr int kAreaWords = 4;
    constexpr int kHeadWords = 11;
    constexpr int kMode = 6 << 27 | 90 << 14 | 90 << 1 | 1; // 32 bits, 90 points an inch
    Sprite out;

    out.area.resize(std::size_t(kAreaWords + kHeadWords + side * side));

    int* area = out.area.data();
    const int bytes = int(out.area.size()) * 4;

    area[0] = bytes;
    area[1] = 1;
    area[2] = kAreaWords * 4;
    area[3] = bytes;

    int* head = area + kAreaWords;

    head[0] = bytes - kAreaWords * 4;

    std::memcpy(&head[1], "picture", 8);
    head[4] = side - 1;
    head[5] = side - 1;
    head[6] = 0;
    head[7] = 31;
    head[8] = head[9] = kHeadWords * 4;
    head[10] = kMode;

    for (int i = 0; i < side * side && std::size_t(i) * 3 + 2 < rgb.size(); ++i)
    {
        const auto part = [&rgb, i](int which)
        {
            return int(static_cast<unsigned char>(rgb[std::size_t(i * 3 + which)]));
        };

        head[kHeadWords + i] = part(0) | part(1) << 8 | part(2) << 16;
    }

    return out;
}

} // namespace updraft::riscos
