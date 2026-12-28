#include "updraft/packager/AppPicture.h"

#include "WindowsResources.h"

#include "updraft/base/Fs.h"
#include "updraft/base/MappedFile.h"
#include "updraft/mac_apps/AppBundle.h"
#include "updraft/pictures/IconSheet.h"

#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <utility>

namespace updraft::packager
{

using base::Fs;
using pictures::IconSheet;
using pictures::Picture;

std::optional<Picture> AppPicture::ofProgram(std::string_view file)
{
    const auto resources = WindowsResources::of(file);
    const Bytes group(resources ? resources->block(WindowsResources::kIconGroup) : std::string_view());

    // Each entry: width, height (0 = 256), colours, nothing, planes, bits, size, and the number of the picture.
    std::pair<std::uint32_t, std::uint32_t> best{ 0, 0 };
    std::optional<std::uint32_t> number;

    const std::uint32_t count = std::min(group.u16(4).value_or(0), std::uint32_t(256));
    for (std::uint32_t i = 0; i < count; ++i)
    {
        const std::uint64_t at = 6 + std::uint64_t(i) * 14;
        const auto size = group.u16(at);
        const auto bits = group.u16(at + 6);
        const auto id = group.u16(at + 12);

        if (!size || !bits || !id)
        {
            break;
        }

        const std::uint32_t wide = (*size & 0xff) == 0 ? 256 : *size & 0xff;
        if (const std::pair now{ wide, *bits }; now > best)
        {
            best = now;
            number = id;
        }
    }

    return number ? IconSheet::windowsEntry(resources->block(WindowsResources::kIcon, number)) : std::nullopt;
}

std::optional<Picture> AppPicture::of(const std::string& path, std::string* why)
{
    std::string none;

    why = why ? why : &none;

    std::error_code ec;
    std::string from = path;

    if (std::filesystem::is_directory(Fs::path(path), ec))
    {
        const auto app = mac_apps::AppBundle::read(path);

        from = app ? app->picture : std::string();

        if (from.empty())
        {
            *why = "it names no picture of its own";

            return std::nullopt;
        }
    }

    base::MappedFile file;

    if (!file.open(from))
    {
        *why = "it can't be read";

        return std::nullopt;
    }

    if (file.data().starts_with("MZ"))
    {
        auto found = ofProgram(file.data());

        if (!found)
        {
            *why = "it has no picture of its own that can be read";
        }

        return found;
    }

    return file.data().starts_with("\x89PNG") ? Picture::fromPng(file.data(), why)
                                              : IconSheet::largest(file.data(), why);
}

} // namespace updraft::packager
