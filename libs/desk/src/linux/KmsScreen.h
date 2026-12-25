#pragma once
#include "updraft/desk/Desktop.h"

#include <memory>
#include <string>
#include <vector>

namespace updraft::desk {

// What the graphics card puts on the monitors, read from the kernel (DRM/KMS): the console, a sign-in screen, X11 and Wayland alike. Only root may.
// The pointer is usually a picture of its own there, and is drawn in. One thread at a time.
class KmsScreen {
public:
    static std::unique_ptr<KmsScreen> open(std::string *why);
    ~KmsScreen();
    std::vector<Display> displays();
    // null with a reason, or with none when that monitor shows nothing just now.
    std::shared_ptr<Picture> grab(int display, std::string *why);

private:
    KmsScreen();
    class Impl;
    std::unique_ptr<Impl> d;
};

} // namespace updraft::desk
