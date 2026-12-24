#pragma once
#include "updraft/model/Export.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

namespace updraft {

// The picture of a package in the software catalogue. It lies beside the catalogue under its own SHA-256, which the catalogue names, twice:
// as a PNG, and plain for old systems that read no PNG. The plain one has no header and one size, so there is nothing in it to misread:
// 32 rows of 32 pixels, then 16 rows of 16, each pixel red, green, blue and opacity.
class UPDRAFT_MODEL_EXPORT SoftwareIcon {
public:
    static constexpr const char *kFolder = "icons";
    static constexpr int kMinSide = 16, kMaxSide = 512, kLarge = 32, kSmall = 16;
    static constexpr std::size_t kMaxPng = 256 * 1024, kPlainBytes = 4 * (kLarge * kLarge + kSmall * kSmall);

    static std::string place(const std::string &hash, bool plain);           // "icons/<hash>.png" or ".raw"
    static bool isPlace(std::string_view name);                              // "<hash>.png" or "<hash>.raw", and nothing else
    // "" when these bytes can be one. Of a PNG only its frame is looked at, before anybody decodes it.
    static std::string problem(std::string_view bytes, bool plain);
    static bool is(std::string_view bytes, std::string_view hash, bool plain);   // what the catalogue named, and one

    struct Pixel { std::uint8_t red = 0, green = 0, blue = 0, opacity = 0; };
    static Pixel at(std::string_view plain, int side, int x, int y);         // side: kLarge or kSmall
    // For screens of 256 colours: one of the 216 colours that every such system has, 36 * red + 6 * green + blue, each 0 to 5.
    static std::uint8_t colour(Pixel p);
};

} // namespace updraft
