#include "updraft/pictures/IconFiles.h"

#include "updraft/base/Crypto.h"
#include "updraft/base/Fs.h"
#include "updraft/model/SoftwareIcon.h"
#include "updraft/pictures/IconSheet.h"

#include <algorithm>

namespace updraft::pictures
{

namespace
{

constexpr std::size_t kMaxFile = 32 * 1024 * 1024;
constexpr int kBest = 256; // what a list of icons shows on a screen with twice the pixels

}

std::string IconFiles::pngHash() const
{
    return base::Crypto::sha256Hex(png);
}

std::string IconFiles::plainHash() const
{
    return base::Crypto::sha256Hex(plain);
}

IconFiles IconFiles::of(const Picture& picture)
{
    IconFiles out;

    // never larger than it is, and smaller still when it does not fit
    for (int side = std::clamp(std::max(picture.width(), picture.height()), SoftwareIcon::kMinSide, kBest);
         side >= SoftwareIcon::kMinSide; side /= 2)
    {
        if (out.png = picture.square(side).toPng(); SoftwareIcon::problem(out.png, false).empty())
        {
            break;
        }
    }

    for (const int side : { SoftwareIcon::kLarge, SoftwareIcon::kSmall })
    {
        out.plain += picture.square(side).pixels();
    }

    return out;
}

std::optional<IconFiles> IconFiles::ofFile(const std::string& path, std::string* why)
{
    const auto bytes = base::Fs::readFile(path, kMaxFile, why);

    if (!bytes)
    {
        return std::nullopt;
    }

    const auto picture =
        bytes->starts_with("\x89PNG") ? Picture::fromPng(*bytes, why) : IconSheet::largest(*bytes, why);

    if (!picture)
    {
        return std::nullopt;
    }

    IconFiles out = of(*picture);
    if (SoftwareIcon::problem(out.png, false).empty() && SoftwareIcon::problem(out.plain, true).empty())
    {
        return out;
    }

    *why = "no icon could be made from it";

    return std::nullopt;
}

} // namespace updraft::pictures
