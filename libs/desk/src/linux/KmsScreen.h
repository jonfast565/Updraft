// +--------------------------------------------------------------------------------------------------+
// | File:        KmsScreen.h                                                                         |
// | Description: What the graphics card puts on the monitors, read from the kernel (DRM/KMS): the    |
// |              console, a sign-in screen, X11 and Wayland alike.                                   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/desk/Backends.h"
#include "updraft/desk/Desktop.h"
#include "updraft/desk/HeldInput.h"
#include "updraft/desk/Picture.h"
#include "updraft/desk/UnsupportedDesktop.h"

#include <memory>
#include <string>
#include <vector>

namespace updraft::desk
{

// What the graphics card puts on the monitors, read from the kernel (DRM/KMS): the console, a sign-in screen, X11 and
// Wayland alike. Only root may. The pointer is usually a picture of its own there, and is drawn in. One thread at a
// time.
class KmsScreen
{
public:
    static std::unique_ptr<KmsScreen> open(std::string* why);
    ~KmsScreen();
    std::vector<Display> displays();

    struct Pointer
    {
        std::shared_ptr<Picture> image;
        int left = 0;
        int top = 0;
    }; // no image: none is shown apart from the picture

    // null with a reason, or with none when that monitor shows nothing just now.
    // With `apart` the pointer goes there, and is not drawn in.
    std::shared_ptr<Picture> grab(int display, std::string* why, Pointer* apart = nullptr);

private:
    KmsScreen();
    class Impl;
    std::unique_ptr<Impl> d;
};

} // namespace updraft::desk
