// +--------------------------------------------------------------------------------------------------+
// | File:        GlImport.h                                                                          |
// | Description: Reads a picture that the graphics card laid out its own way, by asking its driver:  |
// |              EGL and OpenGL ES without a window.                                                 |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/desk/Picture.h"

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace updraft::desk
{

// Reads a picture that the graphics card laid out its own way, by asking its driver: EGL and OpenGL ES without a
// window. Both libraries are looked for when they are needed, so a server without them has no more to install. Belongs
// to the thread that made it.
class GlImport
{
public:
    struct Plane
    {
        int fd;
        std::uint32_t offset;
        std::uint32_t pitch;
    };

    struct Source
    {
        int width;
        int height;
        std::uint32_t format;   // DRM_FORMAT_...
        std::uint64_t modifier; // DRM_FORMAT_MOD_INVALID: not known
        std::vector<Plane> planes;
    };

    static std::unique_ptr<GlImport> make(std::string* why);
    ~GlImport();
    std::shared_ptr<Picture> read(const Source& s, std::string* why);

private:
    GlImport();
    class Impl;
    std::unique_ptr<Impl> d;
};

} // namespace updraft::desk
